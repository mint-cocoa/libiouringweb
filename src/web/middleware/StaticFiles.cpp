#include <serverweb/StaticFiles.h>
#include <serverweb/HttpMethod.h>
#include <serverweb/HttpRequest.h>
#include <serverweb/HttpResponse.h>
#include <serverweb/HttpStatus.h>
#include <serverweb/Router.h>

#include <spdlog/spdlog.h>

#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace serverweb::middleware {

StaticFiles::StaticFiles(StaticFilesOptions opts)
    : opts_(std::move(opts)) {
    std::error_code ec;
    auto canonical = std::filesystem::canonical(opts_.root, ec);
    if (!ec) {
        resolved_root_ = canonical.string();
    } else {
        resolved_root_ = opts_.root.string();
        spdlog::warn("StaticFiles: root path '{}' cannot be resolved: {}",
                     opts_.root.string(), ec.message());
    }

    // Ensure prefix ends with /
    if (!opts_.prefix.empty() && opts_.prefix.back() != '/') {
        opts_.prefix += '/';
    }
    // Ensure prefix starts with /
    if (opts_.prefix.empty() || opts_.prefix.front() != '/') {
        opts_.prefix = "/" + opts_.prefix;
    }
}

void StaticFiles::Process(RequestContext& ctx, NextFn next) {
    // Only handle GET and HEAD
    if (ctx.request.method != HttpMethod::kGet &&
        ctx.request.method != HttpMethod::kHead) {
        next();
        return;
    }

    const std::string_view path = ctx.request.path;

    // Check if path matches our prefix
    if (path.substr(0, opts_.prefix.size()) != opts_.prefix) {
        next();
        return;
    }

    const std::string request_path(path);
    if (auto cached = LookupCachedFile(request_path)) {
        if (IsCacheFresh(*cached)) {
            ServeFile(ctx, *cached);
            return;
        }
        InvalidateCachedFile(request_path, cached);
    }

    bool forbidden = false;
    auto resolved = ResolveFile(request_path, &forbidden);
    if (!resolved) {
        if (forbidden) {
            ctx.response
                .Status(HttpStatus::kForbidden)
                .ContentType("text/plain")
                .Body("Forbidden")
                .Send();
            return;
        }
        next();
        return;
    }

    StoreCachedFile(request_path, resolved);
    ServeFile(ctx, *resolved);
}

std::string_view StaticFiles::MimeFromExtension(std::string_view ext) {
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css")   return "text/css; charset=utf-8";
    if (ext == ".js")    return "application/javascript; charset=utf-8";
    if (ext == ".json")  return "application/json; charset=utf-8";
    if (ext == ".xml")   return "application/xml; charset=utf-8";
    if (ext == ".txt")   return "text/plain; charset=utf-8";
    if (ext == ".csv")   return "text/csv; charset=utf-8";

    if (ext == ".png")   return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif")   return "image/gif";
    if (ext == ".svg")   return "image/svg+xml";
    if (ext == ".ico")   return "image/x-icon";
    if (ext == ".webp")  return "image/webp";
    if (ext == ".avif")  return "image/avif";
    if (ext == ".bmp")   return "image/bmp";

    if (ext == ".woff")  return "font/woff";
    if (ext == ".woff2") return "font/woff2";
    if (ext == ".ttf")   return "font/ttf";
    if (ext == ".otf")   return "font/otf";
    if (ext == ".eot")   return "application/vnd.ms-fontobject";

    if (ext == ".wasm")  return "application/wasm";
    if (ext == ".pdf")   return "application/pdf";
    if (ext == ".zip")   return "application/zip";
    if (ext == ".gz")    return "application/gzip";

    if (ext == ".mp4")   return "video/mp4";
    if (ext == ".webm")  return "video/webm";
    if (ext == ".mp3")   return "audio/mpeg";
    if (ext == ".ogg")   return "audio/ogg";
    if (ext == ".wav")   return "audio/wav";

    if (ext == ".map")   return "application/json";

    return "application/octet-stream";
}

bool StaticFiles::IsContainedWithin(const std::filesystem::path& child,
                                    const std::filesystem::path& parent) {
    const auto& cs = child.native();
    const auto& ps = parent.native();
    if (ps.empty()) return false;
    if (cs == ps) return true;
    if (cs.size() <= ps.size()) return false;
    if (cs.compare(0, ps.size(), ps) != 0) return false;
    // Boundary check: the byte following the matched prefix must be the
    // path separator. Otherwise "/a/b_private" would be accepted as
    // contained within "/a/b". If `parent` itself already ends with a
    // separator (e.g. the filesystem root "/"), the boundary is part of
    // the prefix match above.
    if (ps.back() == '/') return true;
    return cs[ps.size()] == '/';
}

std::string StaticFiles::GenerateETag(std::uint64_t size, std::time_t mtime) {
    // Simple ETag: W/"size-mtime" (weak validator)
    return "W/\"" + std::to_string(size) + "-" + std::to_string(mtime) + "\"";
}

std::shared_ptr<const StaticFiles::CachedFile>
StaticFiles::LookupCachedFile(std::string_view request_path) const {
    std::shared_lock lock(cache_mutex_);
    auto it = cache_.find(std::string(request_path));
    if (it == cache_.end()) return nullptr;
    return it->second;
}

void StaticFiles::StoreCachedFile(std::string request_path,
                                  std::shared_ptr<const CachedFile> file) {
    if (!file) return;
    std::unique_lock lock(cache_mutex_);
    cache_[std::move(request_path)] = std::move(file);
}

void StaticFiles::InvalidateCachedFile(
    std::string_view request_path,
    const std::shared_ptr<const CachedFile>& expected) {
    std::unique_lock lock(cache_mutex_);
    auto it = cache_.find(std::string(request_path));
    if (it != cache_.end() && it->second == expected) {
        cache_.erase(it);
    }
}

std::shared_ptr<const StaticFiles::CachedFile>
StaticFiles::ResolveFile(std::string_view request_path, bool* forbidden) const {
    std::string rel_path(request_path.substr(opts_.prefix.size()));
    std::filesystem::path fs_path = std::filesystem::path(resolved_root_) / rel_path;

    std::error_code ec;
    if (std::filesystem::is_directory(fs_path, ec)) {
        bool found = false;
        for (const auto& idx : opts_.index_files) {
            auto idx_path = fs_path / idx;
            if (std::filesystem::is_regular_file(idx_path, ec)) {
                fs_path = idx_path;
                found = true;
                break;
            }
        }
        if (!found) return nullptr;
    }

    auto resolved = std::filesystem::canonical(fs_path, ec);
    if (ec) return nullptr;

    if (!IsContainedWithin(resolved, std::filesystem::path(resolved_root_))) {
        spdlog::warn("StaticFiles: path traversal attempt blocked: {}", request_path);
        if (forbidden) *forbidden = true;
        return nullptr;
    }

    if (!std::filesystem::is_regular_file(resolved, ec)) {
        return nullptr;
    }

    auto resolved_str = resolved.string();
    struct stat st{};
    if (::stat(resolved_str.c_str(), &st) != 0) {
        return nullptr;
    }

    auto file_size = static_cast<std::uint64_t>(st.st_size);
    auto mtime = st.st_mtime;
    if (file_size > opts_.max_file_size) {
        auto too_large = std::make_shared<CachedFile>();
        too_large->resolved_path = std::move(resolved_str);
        too_large->file_size = file_size;
        too_large->mtime = mtime;
        return too_large;
    }

    auto file = std::make_shared<CachedFile>();
    file->resolved_path = std::move(resolved_str);
    file->file_size = file_size;
    file->mtime = mtime;
    file->content_type = std::string(MimeFromExtension(resolved.extension().string()));
    if (opts_.enable_etag) {
        file->etag = GenerateETag(file_size, mtime);
    }
    if (opts_.enable_last_modified) {
        file->last_modified = FormatLastModified(mtime);
    }
    if (file_size <= opts_.cache_max_file_size) {
        auto body = std::make_shared<std::string>();
        if (!ReadFileBody(file->resolved_path, file_size, *body)) {
            return nullptr;
        }
        file->body = std::move(body);
    }
    return file;
}

bool StaticFiles::IsCacheFresh(const CachedFile& file) const {
    struct stat st{};
    if (::stat(file.resolved_path.c_str(), &st) != 0) {
        return false;
    }
    return static_cast<std::uint64_t>(st.st_size) == file.file_size &&
           st.st_mtime == file.mtime;
}

std::string StaticFiles::FormatLastModified(std::time_t mtime) {
    char buf[64];
    std::strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", std::gmtime(&mtime));
    return buf;
}

bool StaticFiles::ReadFileBody(const std::string& path, std::uint64_t size, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;

    out.resize(size);
    file.read(out.data(), static_cast<std::streamsize>(size));
    return file.good() || file.eof();
}

void StaticFiles::ServeFile(RequestContext& ctx, const CachedFile& file) const {
    if (file.file_size > opts_.max_file_size) {
        ctx.response
            .Status(HttpStatus::kPayloadTooLarge)
            .ContentType("text/plain")
            .Body("File Too Large")
            .Send();
        return;
    }

    if (opts_.enable_etag) {
        auto if_none_match = ctx.request.GetHeader("If-None-Match");
        if (!if_none_match.empty() && if_none_match == file.etag) {
            ctx.response
                .Status(HttpStatus::kNotModified)
                .Header("ETag", file.etag)
                .Send();
            return;
        }
        ctx.response.Header("ETag", file.etag);
    }

    if (opts_.enable_last_modified) {
        ctx.response.Header("Last-Modified", file.last_modified);
    }

    ctx.response.Header(
        "Cache-Control", "public, max-age=" + std::to_string(opts_.max_age));
    ctx.response.ContentType(file.content_type);

    if (ctx.request.method == HttpMethod::kHead) {
        ctx.response
            .Status(HttpStatus::kOk)
            .Header("Content-Length", std::to_string(file.file_size))
            .Send();
        return;
    }

    if (file.body) {
        ctx.response
            .Status(HttpStatus::kOk)
            .Body(*file.body)
            .Send();
        return;
    }

    int fd = ::open(file.resolved_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        ctx.response
            .Status(HttpStatus::kNotFound)
            .ContentType("text/plain")
            .Body("Not Found")
            .Send();
        return;
    }

    ctx.response
        .Status(HttpStatus::kOk)
        .Header("Content-Length", std::to_string(file.file_size))
        .Send();

    if (!ctx.session.SendFile(fd, file.file_size)) {
        ::close(fd);
        ctx.session.Disconnect();
    }
}

} // namespace serverweb::middleware
