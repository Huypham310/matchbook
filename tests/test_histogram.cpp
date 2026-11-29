#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "matchbook/histogram.hpp"

using namespace matchbook;

TEST(Histogram, EmptySampleGivesNoBuckets) {
    EXPECT_TRUE(latency_histogram({}).empty());
    // csv of nothing is just the header, svg still has to be a well-formed document
    EXPECT_EQ(histogram_csv({}),
              "bucket_lo_ns,bucket_hi_ns,count,share_percent,cumulative_percent\n");
    const auto svg = histogram_svg({}, "empty");
    EXPECT_NE(svg.find("<svg"), std::string::npos);
    EXPECT_NE(svg.find("</svg>"), std::string::npos);
}

TEST(Histogram, PowerOfTwoEdges) {
    // 0 and 1 share [0, 2); 2 and 3 are [2, 4); 4 starts a new bucket; the edge value belongs
    // to the bucket it starts, not the one it ends
    const auto h = latency_histogram({0, 1, 2, 3, 4, 7, 8});
    ASSERT_EQ(h.size(), 4u);
    EXPECT_EQ(h[0].lo_ns, 0u);
    EXPECT_EQ(h[0].hi_ns, 2u);
    EXPECT_EQ(h[0].count, 2u);
    EXPECT_EQ(h[1].lo_ns, 2u);
    EXPECT_EQ(h[1].count, 2u);
    EXPECT_EQ(h[2].lo_ns, 4u);
    EXPECT_EQ(h[2].hi_ns, 8u);
    EXPECT_EQ(h[2].count, 2u);
    EXPECT_EQ(h[3].lo_ns, 8u);
    EXPECT_EQ(h[3].count, 1u);
}

TEST(Histogram, KeepsEmptyBucketsInTheMiddle) {
    // a gap between two humps must stay in the output (with count 0), not be squeezed out
    const auto h = latency_histogram({20, 21, 5000});
    ASSERT_GE(h.size(), 3u);
    EXPECT_EQ(h.front().lo_ns, 16u);
    EXPECT_EQ(h.back().lo_ns, 4096u);
    std::size_t total = 0, empty = 0;
    for (const auto& b : h) {
        total += b.count;
        if (b.count == 0) ++empty;
    }
    EXPECT_EQ(total, 3u);
    EXPECT_GT(empty, 0u);
}

TEST(Histogram, LargestValueFits) {
    const auto h = latency_histogram({0xFFFFFFFFu});
    ASSERT_EQ(h.size(), 1u);
    EXPECT_EQ(h[0].lo_ns, std::uint64_t{1} << 31);
    EXPECT_EQ(h[0].hi_ns, std::uint64_t{1} << 32);
}

TEST(Histogram, CsvCountsAndCumulative) {
    const auto csv = histogram_csv(latency_histogram({10, 10, 10, 100}));
    std::istringstream in(csv);
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(in, line)) lines.push_back(line);
    ASSERT_EQ(lines.size(), 1u + 4u);  // header + buckets 8, 16, 32, 64
    EXPECT_EQ(lines[1], "8,16,3,75.0000,75.0000");
    EXPECT_EQ(lines[2], "16,32,0,0.0000,75.0000");
    EXPECT_EQ(lines[4], "64,128,1,25.0000,100.0000");
}

TEST(Histogram, SvgLooksSane) {
    std::vector<std::uint32_t> lat(1000, 40);
    lat.push_back(4'000'000);  // one preempted message far out in the tail
    const auto h = latency_histogram(lat);
    const auto svg = histogram_svg(h, "paced <test> & co");
    EXPECT_EQ(svg.rfind("<svg", 0), 0u);
    EXPECT_NE(svg.find("</svg>"), std::string::npos);
    // title is escaped
    EXPECT_NE(svg.find("paced &lt;test&gt; &amp; co"), std::string::npos);
    // one <rect> per non-empty bucket plus the white background
    std::size_t rects = 0;
    for (auto at = svg.find("<rect"); at != std::string::npos; at = svg.find("<rect", at + 1)) {
        ++rects;
    }
    EXPECT_EQ(rects, 2u + 1u);
    // deterministic: same input, same bytes (the docs sample gets diffed in git)
    EXPECT_EQ(svg, histogram_svg(h, "paced <test> & co"));
}

TEST(Histogram, WriteTextFileRoundTrip) {
    const std::string path = "matchbook_hist_test.tmp";
    ASSERT_TRUE(write_text_file(path, "a,b\n1,2\n"));
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    EXPECT_EQ(ss.str(), "a,b\n1,2\n");  // no \r\n translation
    f.close();
    std::remove(path.c_str());
    EXPECT_FALSE(write_text_file("no_such_dir_xyz/hist.csv", "x"));
}
