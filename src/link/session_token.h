// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_SESSION_TOKEN_H_
#define VECOSIM_LINK_SESSION_TOKEN_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vecosim::link {

/// Name of the environment variable that passes the session token from the GUI to the engine.
inline constexpr const char* kSessionTokenVariable = "VECOSIM_ENGINE_TOKEN";

/**
 * @brief A random 128-bit token that identifies one engine run.
 *
 * The GUI creates one per run and passes it to the engine in the environment (kSessionTokenVariable), not on the
 * command line, where other users could read it. The engine's Hello and every data header carry it, so the GUI ignores
 * stray connections from other local processes. It is no protection against a process of the same user, which could
 * read the engine's environment anyway.
 */
class SessionToken {
   public:
    /// Number of bytes of a token.
    static constexpr std::size_t kSize = 16;

    /// @return A new token from the operating system's random source (std::random_device).
    static SessionToken Random();

    /**
     * @brief Reads a token written by Hex().
     * @param hex 32 hexadecimal digits, upper or lower case.
     * @return The token, or no value if the text is not a token.
     */
    static std::optional<SessionToken> FromHex(std::string_view hex);

    /**
     * @brief Reads a token from its bytes, as carried by the link's messages.
     * @param bytes Exactly kSize bytes.
     * @return The token, or no value for a wrong size.
     */
    static std::optional<SessionToken> FromBytes(std::string_view bytes);

    /// @return The token as 32 lower-case hexadecimal digits.
    [[nodiscard]] std::string Hex() const;

    /// @return The token's bytes, for the link's messages.
    [[nodiscard]] std::string Bytes() const;

    /**
     * @brief Compares with the bytes of a received message, without revealing through timing where they differ.
     * @param bytes The received bytes.
     * @return True if they are this token.
     */
    [[nodiscard]] bool Matches(std::string_view bytes) const;

    /// @return True if both tokens are equal.
    friend bool operator==(const SessionToken& lhs, const SessionToken& rhs) { return lhs.bytes_ == rhs.bytes_; }

    /// @return True if the tokens differ.
    friend bool operator!=(const SessionToken& lhs, const SessionToken& rhs) { return !(lhs == rhs); }

   private:
    SessionToken() = default;

    std::array<std::uint8_t, kSize> bytes_ {};
};

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_SESSION_TOKEN_H_
