#include "matchbook/histogram.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <fstream>

namespace matchbook {

namespace {

/// printf into a std::string (the SVG is built from lots of small formatted pieces).
std::string fmt(const char* format, ...) {
    char buf[256];
    std::va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    return buf;
}

std::string xml_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            default:
                out += c;
        }
    }
    return out;
}

}  // namespace

std::vector<HistBucket> latency_histogram(const std::vector<std::uint32_t>& latency_ns) {
    if (latency_ns.empty()) return {};
    // 33 slots: bucket 0 is [0, 2) ns, bucket 32 would start at 2^32 (never reached by uint32)
    // bucket b chứa các giá trị trong [2^b, 2^(b+1)); 0 và 1 dồn chung vào bucket 0
    std::vector<std::size_t> counts(33, 0);
    for (std::uint32_t ns : latency_ns) {
        std::size_t b = 0;
        while (b < 32 && (std::uint64_t{1} << (b + 1)) <= ns) ++b;
        ++counts[b];
    }
    std::size_t first = 0, last = counts.size() - 1;
    while (counts[first] == 0) ++first;
    while (counts[last] == 0) --last;

    std::vector<HistBucket> out;
    for (std::size_t b = first; b <= last; ++b) {
        out.push_back({b == 0 ? 0 : std::uint64_t{1} << b, std::uint64_t{1} << (b + 1), counts[b]});
    }
    return out;
}

std::string histogram_csv(const std::vector<HistBucket>& buckets) {
    std::size_t total = 0;
    for (const auto& b : buckets) total += b.count;

    std::string out = "bucket_lo_ns,bucket_hi_ns,count,share_percent,cumulative_percent\n";
    std::size_t running = 0;
    for (const auto& b : buckets) {
        running += b.count;
        const double denom = total > 0 ? static_cast<double>(total) : 1.0;
        out += fmt("%llu,%llu,%zu,%.4f,%.4f\n", static_cast<unsigned long long>(b.lo_ns),
                   static_cast<unsigned long long>(b.hi_ns), b.count,
                   100.0 * static_cast<double>(b.count) / denom,
                   100.0 * static_cast<double>(running) / denom);
    }
    return out;
}

std::string histogram_svg(const std::vector<HistBucket>& buckets, const std::string& title) {
    // canvas and plot area (px); the left / bottom margins hold the axis labels
    constexpr double kW = 760, kH = 380;
    constexpr double kLeft = 64, kRight = 16, kTop = 44, kBottom = 96;
    const double plot_w = kW - kLeft - kRight;
    const double plot_h = kH - kTop - kBottom;

    std::size_t max_count = 1, total = 0;
    for (const auto& b : buckets) {
        max_count = std::max(max_count, b.count);
        total += b.count;
    }
    // y axis is log10: a count c maps to log10(c) + 1 "units", so a single message still gets a
    // visible bar and zero stays at the baseline. decades = ticks above the first (1, 10, ...)
    // (log scale vì cột chính hàng triệu còn đuôi chỉ vài chục, scale tuyến tính sẽ mất đuôi)
    const int decades =
        std::max(1, static_cast<int>(std::ceil(std::log10(static_cast<double>(max_count)))));
    const double units = decades + 1;
    auto y_of = [&](double v) { return kTop + plot_h * (1.0 - v / units); };

    std::string s;
    s +=
        fmt("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%.0f\" height=\"%.0f\" "
            "viewBox=\"0 0 %.0f %.0f\" font-family=\"sans-serif\" font-size=\"11\">\n",
            kW, kH, kW, kH);
    s += fmt("<rect width=\"%.0f\" height=\"%.0f\" fill=\"#ffffff\"/>\n", kW, kH);
    s += fmt("<text x=\"%.0f\" y=\"24\" font-size=\"14\" font-weight=\"bold\">%s</text>\n", kLeft,
             xml_escape(title).c_str());

    // horizontal grid + y labels at 1, 10, 100, ...
    for (int d = 0; d <= decades; ++d) {
        const double y = y_of(d + 1.0);
        s += fmt("<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"#dddddd\"/>\n",
                 kLeft, y, kW - kRight, y);
        s += fmt("<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"end\">%.0f</text>\n", kLeft - 6, y + 4,
                 std::pow(10.0, d));
    }
    s +=
        fmt("<text x=\"14\" y=\"%.1f\" text-anchor=\"middle\" transform=\"rotate(-90 14 %.1f)\">"
            "messages per bucket (log scale)</text>\n",
            kTop + plot_h / 2, kTop + plot_h / 2);

    // bars + x labels (lower edge of each bucket, rotated so 20+ of them fit)
    const double slot = buckets.empty() ? plot_w : plot_w / static_cast<double>(buckets.size());
    const double base = y_of(0.0);
    for (std::size_t i = 0; i < buckets.size(); ++i) {
        const auto& b = buckets[i];
        const double x = kLeft + slot * static_cast<double>(i);
        if (b.count > 0) {
            const double v = std::log10(static_cast<double>(b.count)) + 1.0;
            const double y = y_of(v);
            s +=
                fmt("<rect x=\"%.1f\" y=\"%.1f\" width=\"%.1f\" height=\"%.1f\" fill=\"#3b7dd8\">"
                    "<title>[%llu, %llu) ns: %zu messages</title></rect>\n",
                    x + 1, y, slot - 2, base - y, static_cast<unsigned long long>(b.lo_ns),
                    static_cast<unsigned long long>(b.hi_ns), b.count);
            s += fmt(
                "<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"middle\" font-size=\"9\">%zu</text>\n",
                x + slot / 2, y - 3, b.count);
        }
        const double lx = x + slot / 2;
        s +=
            fmt("<text x=\"%.1f\" y=\"%.1f\" text-anchor=\"end\" transform=\"rotate(-45 %.1f "
                "%.1f)\">%llu</text>\n",
                lx, base + 14, lx, base + 14, static_cast<unsigned long long>(b.lo_ns));
    }
    s += fmt("<line x1=\"%.1f\" y1=\"%.1f\" x2=\"%.1f\" y2=\"%.1f\" stroke=\"#444444\"/>\n", kLeft,
             base, kW - kRight, base);
    s +=
        fmt("<text x=\"%.1f\" y=\"%.0f\" text-anchor=\"middle\">latency (ns), lower edge of each "
            "power-of-two bucket; %zu messages</text>\n",
            kLeft + plot_w / 2, kH - 8, total);
    s += "</svg>\n";
    return s;
}

bool write_text_file(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(f);
}

}  // namespace matchbook
