#pragma once
#include <stdexcept>
#include <string>

namespace ms {

/// Базовый класс всех ошибок проекта (тема 6: иерархия исключений).
class Error : public std::runtime_error {
public:
    explicit Error(const std::string& m) : std::runtime_error(m) {}
};

class FileError    : public Error { public: using Error::Error; };
class AudioError   : public Error { public: using Error::Error; };
class CommandError : public Error { public: using Error::Error; };

class FormatError : public Error {
public:
    FormatError(std::size_t line, const std::string& m)
        : Error("строка " + std::to_string(line) + ": " + m), line_(line) {}
    std::size_t line() const noexcept { return line_; }
private:
    std::size_t line_;
};

} // namespace ms