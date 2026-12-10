#include "aidj/data/Database.h"

#include <sqlite3.h>

#include <chrono>
#include <ctime>

namespace aidj::data
{

namespace
{
[[noreturn]] void fail (sqlite3* db, std::string_view what)
{
    throw DatabaseError (std::string (what) + ": " + (db != nullptr ? sqlite3_errmsg (db) : "unknown error"));
}
} // namespace

//==============================================================================
Statement::Statement (sqlite3* database, std::string_view sql) : db (database)
{
    if (sqlite3_prepare_v2 (db, sql.data(), static_cast<int> (sql.size()), &stmt, nullptr) != SQLITE_OK)
        fail (db, "Failed to prepare SQL");
}

Statement::~Statement()
{
    sqlite3_finalize (stmt);
}

Statement::Statement (Statement&& other) noexcept : db (other.db), stmt (other.stmt)
{
    other.stmt = nullptr;
}

Statement& Statement::bind (int index, std::int64_t value)
{
    if (sqlite3_bind_int64 (stmt, index, value) != SQLITE_OK)
        fail (db, "bind");
    return *this;
}

Statement& Statement::bind (int index, double value)
{
    if (sqlite3_bind_double (stmt, index, value) != SQLITE_OK)
        fail (db, "bind");
    return *this;
}

Statement& Statement::bind (int index, std::string_view text)
{
    if (sqlite3_bind_text (stmt, index, text.data(), static_cast<int> (text.size()), SQLITE_TRANSIENT) != SQLITE_OK)
        fail (db, "bind");
    return *this;
}

Statement& Statement::bindBlob (int index, std::span<const std::uint8_t> data)
{
    const auto rc = data.empty() ? sqlite3_bind_zeroblob (stmt, index, 0)
                                 : sqlite3_bind_blob (stmt, index, data.data(), static_cast<int> (data.size()), SQLITE_TRANSIENT);
    if (rc != SQLITE_OK)
        fail (db, "bind");
    return *this;
}

Statement& Statement::bindNull (int index)
{
    if (sqlite3_bind_null (stmt, index) != SQLITE_OK)
        fail (db, "bind");
    return *this;
}

bool Statement::step()
{
    const auto rc = sqlite3_step (stmt);
    if (rc == SQLITE_ROW)
        return true;
    if (rc == SQLITE_DONE)
        return false;
    fail (db, "SQL step failed");
}

void Statement::run()
{
    while (step())
    {
    }
}

void Statement::reset()
{
    sqlite3_reset (stmt);
    sqlite3_clear_bindings (stmt);
}

bool Statement::isNull (int column) const { return sqlite3_column_type (stmt, column) == SQLITE_NULL; }
std::int64_t Statement::getInt (int column) const { return sqlite3_column_int64 (stmt, column); }
double Statement::getDouble (int column) const { return sqlite3_column_double (stmt, column); }

std::string Statement::getText (int column) const
{
    const auto* text = sqlite3_column_text (stmt, column);
    const auto bytes = sqlite3_column_bytes (stmt, column);
    return text != nullptr ? std::string (reinterpret_cast<const char*> (text), static_cast<std::size_t> (bytes)) : std::string();
}

std::vector<std::uint8_t> Statement::getBlob (int column) const
{
    const auto* data = static_cast<const std::uint8_t*> (sqlite3_column_blob (stmt, column));
    const auto bytes = sqlite3_column_bytes (stmt, column);
    return data != nullptr ? std::vector<std::uint8_t> (data, data + bytes) : std::vector<std::uint8_t>();
}

std::optional<double> Statement::getOptionalDouble (int column) const
{
    if (isNull (column))
        return std::nullopt;
    return getDouble (column);
}

//==============================================================================
Database::Database (const std::filesystem::path& file)
{
    const auto utf8 = file.u8string();
    const std::string path (reinterpret_cast<const char*> (utf8.data()), utf8.size());
    if (sqlite3_open_v2 (path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr)
        != SQLITE_OK)
    {
        const std::string message = db != nullptr ? sqlite3_errmsg (db) : "out of memory";
        sqlite3_close (db);
        db = nullptr;
        throw DatabaseError ("Cannot open database '" + path + "': " + message);
    }
    sqlite3_busy_timeout (db, 3000);
    exec ("PRAGMA foreign_keys = ON;");
    if (path != ":memory:")
        exec ("PRAGMA journal_mode = WAL;");
    exec ("PRAGMA synchronous = NORMAL;");
}

Database::~Database()
{
    sqlite3_close_v2 (db);
}

void Database::exec (std::string_view sql)
{
    const std::string s (sql);
    char* error = nullptr;
    if (sqlite3_exec (db, s.c_str(), nullptr, nullptr, &error) != SQLITE_OK)
    {
        const std::string message = error != nullptr ? error : "unknown";
        sqlite3_free (error);
        throw DatabaseError ("SQL error: " + message);
    }
}

Statement Database::prepare (std::string_view sql) { return Statement (db, sql); }
std::int64_t Database::lastInsertId() const { return sqlite3_last_insert_rowid (db); }
int Database::changes() const { return sqlite3_changes (db); }

int Database::userVersion()
{
    auto s = prepare ("PRAGMA user_version;");
    return s.step() ? static_cast<int> (s.getInt (0)) : 0;
}

void Database::setUserVersion (int version)
{
    exec ("PRAGMA user_version = " + std::to_string (version) + ";");
}

Database::Transaction::Transaction (Database& d) : database (d)
{
    database.exec ("BEGIN IMMEDIATE;");
}

Database::Transaction::~Transaction()
{
    if (! done)
    {
        try
        {
            database.exec ("ROLLBACK;");
        }
        catch (...)
        {
        }
    }
}

void Database::Transaction::commit()
{
    database.exec ("COMMIT;");
    done = true;
}

std::string utcNowIso()
{
    const auto now = std::chrono::system_clock::to_time_t (std::chrono::system_clock::now());
    std::tm tm {};
#if defined(_WIN32)
    gmtime_s (&tm, &now);
#else
    gmtime_r (&now, &tm);
#endif
    char buf[32];
    std::strftime (buf, sizeof (buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

} // namespace aidj::data
