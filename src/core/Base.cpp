#include <tiloryta/core/Base.hpp>
#include <tiloryta/core/VersionInfo.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

std::string_view errorCodeName(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::Unknown: return "Unknown";
    case ErrorCode::InvalidArgument: return "InvalidArgument";
    case ErrorCode::NotFound: return "NotFound";
    case ErrorCode::AlreadyExists: return "AlreadyExists";
    case ErrorCode::ParseError: return "ParseError";
    case ErrorCode::ValidationFailed: return "ValidationFailed";
    case ErrorCode::VersionMismatch: return "VersionMismatch";
    case ErrorCode::IoError: return "IoError";
    case ErrorCode::Unsupported: return "Unsupported";
    case ErrorCode::OutOfRange: return "OutOfRange";
    case ErrorCode::PermissionDenied: return "PermissionDenied";
    case ErrorCode::OutOfMemory: return "OutOfMemory";
    case ErrorCode::SystemError: return "SystemError";
    }
    return "Unknown";
}

std::string Error::describe() const {
    std::string s(errorCodeName(code));
    s += ": ";
    s += message;
    if (!context.empty()) {
        s += " [";
        s += context;
        s += "]";
    }
    return s;
}

Version libraryVersion() noexcept { return {TILORYTA_VERSION_MAJOR, TILORYTA_VERSION_MINOR, TILORYTA_VERSION_PATCH}; }
std::string_view libraryVersionString() noexcept { return TILORYTA_VERSION_STRING; }
std::string_view libraryGitCommit() noexcept { return TILORYTA_GIT_COMMIT; }

} // namespace tiloryta
