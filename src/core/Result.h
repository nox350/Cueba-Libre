#pragma once

#include <QString>

#include <optional>
#include <utility>
#include <variant>

namespace cueba {

// Catégorie d'erreur, exploitable par le code ; le message est destiné à l'opérateur (français).
enum class ErrorCode {
    InvalidArgument,
    NotFound,
    AlreadyExists,
    InvalidState,
    LockedInShowMode,
    CycleDetected,
    ParseError,
    UnsupportedVersion,
    IoError,
};

struct Error {
    ErrorCode code;
    QString message;
};

// Résultat d'une opération : une valeur ou une erreur. Accéder à la valeur d'un résultat
// en erreur (ou l'inverse) est une faute de programmation et arrête le processus.
template <typename T>
class [[nodiscard]] Result {
public:
    Result(T value) : m_data(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : m_data(std::in_place_index<1>, std::move(error)) {}

    bool ok() const { return m_data.index() == 0; }
    explicit operator bool() const { return ok(); }

    T& value() & { check(true); return std::get<0>(m_data); }
    const T& value() const& { check(true); return std::get<0>(m_data); }
    T&& value() && { check(true); return std::get<0>(std::move(m_data)); }
    const Error& error() const { check(false); return std::get<1>(m_data); }

private:
    void check(bool wantValue) const
    {
        if (ok() != wantValue)
            qFatal("Result : accès invalide (%s)", wantValue ? "valeur absente" : "aucune erreur");
    }
    std::variant<T, Error> m_data;
};

template <>
class [[nodiscard]] Result<void> {
public:
    Result() = default;
    Result(Error error) : m_error(std::move(error)) {}

    bool ok() const { return !m_error.has_value(); }
    explicit operator bool() const { return ok(); }
    const Error& error() const
    {
        if (ok())
            qFatal("Result<void> : aucune erreur");
        return *m_error;
    }

private:
    std::optional<Error> m_error;
};

} // namespace cueba
