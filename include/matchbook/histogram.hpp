#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace matchbook {

/// One power-of-two latency bucket: [lo_ns, hi_ns). The first bucket is [0, 2) ns, the rest are
/// [2^b, 2^(b+1)).
struct HistBucket {
    std::uint64_t lo_ns = 0;
    std::uint64_t hi_ns = 0;
    std::size_t count = 0;
};

/// Buckets a latency sample (nanoseconds) into power-of-two bins.
///
/// The result is one contiguous run from the first to the last non-empty bin, so empty bins in
/// the middle stay visible (a gap between two humps is information). Empty input gives an empty
/// vector.
std::vector<HistBucket> latency_histogram(const std::vector<std::uint32_t>& latency_ns);

/// CSV with a header row: bucket_lo_ns,bucket_hi_ns,count,share_percent,cumulative_percent.
/// Meant to be pasted into a spreadsheet or plotted with anything else.
std::string histogram_csv(const std::vector<HistBucket>& buckets);

/// Small standalone SVG bar chart (log-scaled counts, so a tail of a few dozen messages is still
/// visible next to millions in the main hump). `title` is escaped; no external fonts / scripts.
std::string histogram_svg(const std::vector<HistBucket>& buckets, const std::string& title);

/// Writes `text` to `path` (binary mode, so Windows doesn't turn "\n" into "\r\n" in the docs).
/// Returns false if the file can't be opened or written.
bool write_text_file(const std::string& path, const std::string& text);

}  // namespace matchbook
