#pragma once

#include <serverweb/Middleware.h>

#include <cstdint>
#include <ctime>
#include <filesystem>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace serverweb::middleware {

struct StaticFilesOptions {
    std::filesystem::path root;
    std::string prefix = "/";
    bool enable_etag = true;
    bool enable_last_modified = true;
    std::uint32_t max_age = 3600;
    std::vector<std::string> index_files = {"index.html"};
    std::uint64_t max_file_size = 50 * 1024 * 1024;  // 50MB
    std::uint64_t cache_max_file_size = 64 * 1024;   // 64KB
};

class StaticFiles : public IMiddleware {
public:
    explicit StaticFiles(StaticFilesOptions opts);
    void Process(RequestContext& ctx, NextFn next) override;

    // Returns true iff `child` is the same path as `parent` or strictly
    // nested inside it. Both arguments must already be canonical absolute
    // paths; no normalization is applied. Uses a path-separator boundary
    // check so that "/a/b_private" is NOT contained within "/a/b".
    static bool IsContainedWithin(const std::filesystem::path& child,
                                  const std::filesystem::path& parent);

private:
    struct CachedFile {
        std::string resolved_path;
        std::string content_type;
        std::string etag;
        std::string last_modified;
        std::shared_ptr<const std::string> body;
        std::uint64_t file_size = 0;
        std::time_t mtime = 0;
    };

    static std::string_view MimeFromExtension(std::string_view ext);
    static std::string GenerateETag(std::uint64_t size, std::time_t mtime);

    std::shared_ptr<const CachedFile> LookupCachedFile(std::string_view request_path) const;
    void StoreCachedFile(std::string request_path, std::shared_ptr<const CachedFile> file);
    void InvalidateCachedFile(std::string_view request_path,
                              const std::shared_ptr<const CachedFile>& expected);
    std::shared_ptr<const CachedFile> ResolveFile(std::string_view request_path,
                                                  bool* forbidden) const;
    bool IsCacheFresh(const CachedFile& file) const;
    static std::string FormatLastModified(std::time_t mtime);
    static bool ReadFileBody(const std::string& path, std::uint64_t size, std::string& out);
    void ServeFile(RequestContext& ctx, const CachedFile& file) const;

    StaticFilesOptions opts_;
    std::string resolved_root_;  // canonical root path for traversal checks
    mutable std::shared_mutex cache_mutex_;
    mutable std::unordered_map<std::string, std::shared_ptr<const CachedFile>> cache_;
};

} // namespace serverweb::middleware
