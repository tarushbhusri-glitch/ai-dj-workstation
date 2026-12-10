#pragma once
// Thin RAII wrapper over SQLite (public domain, vendored). No ORM: explicit SQL with bound
// parameters only (never string-concatenated values -> no SQL injection).
// A Database object must be used from one thread at a time.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace aidj::data
{

class DatabaseError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class Statement
{
public:
    Statement (sqlite3* db, std::string_view sql);
    ~Statement();
    Statement (Statement&& other) noexcept;
    Statement& operator= (Statement&&) = delete;
    Statement (const Statement&) = delete;

    Statement& bind (int index, std::int64_t value);
    Statement& bind (int index, int value) { return bind (index, static_cast<std::int64_t> (value)); }
    Statement& bind (int index, double value);
    Statement& bind (int index, std::string_view text);
    Statement& bind (int index, const char* text) { return bind (index, std::string_view (text)); }
    Statement& bind (int index, const std::string& text) { return bind (index, std::string_view (text)); }
    Statement& bindBlob (int index, std::span<const std::uint8_t> data);
    Statement& bindNull (int index);
    template <typename T>
    Statement& bindOptional (int index, const std::optional<T>& v)
    {
        return v ? bind (index, *v) : bindNull (index);
    }

    /** Advances; returns true while a row is available. */
    bool step();
    /** Runs to completion (for statements that return no rows). */
    void run();
    void reset();

    [[nodiscard]] bool isNull (int column) const;
    [[nodiscard]] std::int64_t getInt (int column) const;
    [[nodiscard]] double getDouble (int column) const;
    [[nodiscard]] std::string getText (int column) const;
    [[nodiscard]] std::vector<std::uint8_t> getBlob (int column) const;
    [[nodiscard]] std::optional<double> getOptionalDouble (int column) const;

private:
    sqlite3* db = nullptr;
    sqlite3_stmt* stmt = nullptr;
};

class Database
{
public:
    /** Opens (creating if needed) a database file. Use ":memory:" for an in-memory database. */
    explicit Database (const std::filesystem::path& file);
    ~Database();
    Database (const Database&) = delete;
    Database& operator= (const Database&) = delete;

    void exec (std::string_view sql);
    [[nodiscard]] Statement prepare (std::string_view sql);
    [[nodiscard]] std::int64_t lastInsertId() const;
    [[nodiscard]] int changes() const;

    [[nodiscard]] int userVersion();
    void setUserVersion (int version);

    /** RAII transaction: commits on commit(), rolls back if destroyed without commit. */
    class Transaction
    {
    public:
        explicit Transaction (Database& db);
        ~Transaction();
        void commit();
        Transaction (const Transaction&) = delete;
        Transaction& operator= (const Transaction&) = delete;

    private:
        Database& database;
        bool done = false;
    };

    [[nodiscard]] sqlite3* handle() const noexcept { return db; }

private:
    sqlite3* db = nullptr;
};

/** Current UTC time as ISO-8601 ("2026-12-10T05:14:14Z"). */
[[nodiscard]] std::string utcNowIso();

} // namespace aidj::data
