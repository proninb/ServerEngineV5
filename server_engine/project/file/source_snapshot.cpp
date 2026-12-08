#include "source_snapshot.hpp"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <new>
#include <stdexcept>
#include <system_error>
#include <utility>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif
namespace cw::server {
snapshot_result read_source_snapshot(const std::filesystem::path& path, std::string& output) noexcept {
    output.clear();
    try {
#if defined(_WIN32)
        // Same deny-write/delete sharing as V4's acquire_file_content_fast.
        struct handle { HANDLE value; ~handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); } };
        handle file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
        if (file.value == INVALID_HANDLE_VALUE) {
            const auto error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return snapshot_result::missing;
            if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) return snapshot_result::changed_during_read;
            return snapshot_result::failed;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file.value, &size) || size.QuadPart < 0 ||
            static_cast<std::uint64_t>(size.QuadPart) > (std::numeric_limits<std::uint32_t>::max)()) return snapshot_result::failed;
        std::string bytes(static_cast<std::size_t>(size.QuadPart), '\0');
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const auto chunk = static_cast<DWORD>((std::min)(bytes.size()-offset, std::size_t{1024u*1024u*1024u}));
            DWORD count = 0;
            if (!ReadFile(file.value, bytes.data()+offset, chunk, &count, nullptr) || count != chunk) return snapshot_result::changed_during_read;
            offset += count;
        }
#else
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) return ec == std::errc::no_such_file_or_directory ? snapshot_result::missing : snapshot_result::failed;
        const auto time = std::filesystem::last_write_time(path, ec);
        if (ec || size > (std::numeric_limits<std::uint32_t>::max)()) return snapshot_result::failed;
        std::ifstream in(path, std::ios::binary);
        if (!in) return snapshot_result::failed;
        std::string bytes(static_cast<std::size_t>(size), '\0');
        if (!bytes.empty()) {
            in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            if (in.gcount() != static_cast<std::streamsize>(bytes.size())) return snapshot_result::changed_during_read;
        }
        const auto after_size = std::filesystem::file_size(path, ec);
        if (ec) return ec == std::errc::no_such_file_or_directory ? snapshot_result::changed_during_read : snapshot_result::failed;
        const auto after_time = std::filesystem::last_write_time(path, ec);
        if (ec || size != after_size || time != after_time) return snapshot_result::changed_during_read;
#endif
        output = std::move(bytes);
        return snapshot_result::acquired;
    } catch (const std::bad_alloc&) { return snapshot_result::allocation_failed; }
      catch (const std::length_error&) { return snapshot_result::allocation_failed; }
      catch (...) { return snapshot_result::failed; }
}
}
