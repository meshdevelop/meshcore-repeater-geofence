// Downloading the geofence location list (meshdevelop fork): version.txt parsing,
// checking repeaters.bin while it streams in, the schedule, and how the filter
// installs a download (driven here by a fake fetcher instead of HTTPS).
#include <gtest/gtest.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../../examples/simple_repeater/GeoFenceFilter.h"

namespace {

using GeoFenceFetch::Fetcher;

void put32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xff);
}

// A list in the repeaters.bin format with `n` repeaters around Amsterdam.
std::vector<uint8_t> makeList(uint32_t n, uint32_t generated = 1796000000) {
  std::vector<uint8_t> b = {'M', 'C', 'R', 'L', 1, 3, 0, 0};
  put32(b, generated);
  put32(b, n);
  put32(b, 49500000);
  put32(b, 55000000);
  put32(b, 1500000);
  put32(b, 9500000);
  for (uint32_t i = 0; i < n; i++) {
    b.push_back(0x10 + (uint8_t)i); b.push_back(0x00); b.push_back(0x00);
    uint16_t la = (uint16_t)lround((52.37 - 49.5) / 5.5 * 65535), lo = (uint16_t)lround((4.9 - 1.5) / 8.0 * 65535);
    b.push_back(la & 0xff); b.push_back(la >> 8);
    b.push_back(lo & 0xff); b.push_back(lo >> 8);
  }
  put32(b, GeoFence::crc32(b.data(), b.size()));
  return b;
}

uint32_t trailer(const std::vector<uint8_t>& b) { return GeoFence::readU32(&b[b.size() - 4]); }

// A fetcher the test steers: what start() answers, and what poll() reports.
class FakeFetcher : public Fetcher {
 public:
  FsMock* fs;
  bool accept = true;
  const char* refuse_why = "low memory 40k/12k";
  int starts = 0;
  std::string last_url;
  uint32_t last_crc = 0;
  std::string last_tmp;
  bool busy = false;
  Outcome outcome = UNCHANGED;
  std::vector<uint8_t> download;  // written to the tmp file on DOWNLOADED
  const char* detail = "";

  explicit FakeFetcher(FsMock* f) : fs(f) {}

  bool start(const char* base_url, uint32_t crc, const char* tmp_path, char* why, size_t why_size) override {
    if (!accept) {
      snprintf(why, why_size, "%s", refuse_why);
      return false;
    }
    starts++;
    last_url = base_url;
    last_crc = crc;
    last_tmp = tmp_path;
    busy = true;
    return true;
  }
  Outcome poll(char* d, size_t size) override {
    if (busy) return BUSY;
    if (outcome == DOWNLOADED) fs->raw(last_tmp.c_str()) = download;
    snprintf(d, size, "%s", detail);
    return outcome;
  }
};

class FetchTest : public ::testing::Test {
 protected:
  FsMock fs{true};
  GeoFenceFilter geo;
  FakeFetcher fetcher{&fs};
  uint32_t t0 = 1000;

  void SetUp() override {
    geo.setFetcher(&fetcher);
    geo.load(&fs);
  }

  std::string run(const char* cmd) {
    char buf[160];
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    const char* parts[6];
    int n = mesh::Utils::parseTextParts(buf, parts, 6, ' ');
    char reply[FILTER_REPLY_SIZE_FOR_TEST] = "";
    geo.handleCommand(&fs, parts + 2, n - 2, reply, sizeof(reply));
    EXPECT_LT(strlen(reply), sizeof(reply)) << cmd;
    return reply;
  }

  // Through the boot delay to the first start.
  void bootAndStart() {
    run("filter geo 52.37 4.9 15");
    geo.loop(&fs, t0);
    geo.loop(&fs, t0 + GeoFenceFetch::BOOT_DELAY_MS);
    ASSERT_EQ(fetcher.starts, 1);
  }

  void finish(Fetcher::Outcome outcome, uint32_t at) {
    fetcher.busy = false;
    fetcher.outcome = outcome;
    geo.loop(&fs, at);
  }

  static const size_t FILTER_REPLY_SIZE_FOR_TEST = 160;
};

}  // namespace

// --- version.txt -----------------------------------------------------------------

TEST(GeoFenceVersionLine, Parses) {
  GeoFenceFetch::VersionLine v;
  ASSERT_TRUE(GeoFenceFetch::parseVersionLine("MCRL 1 1796169600 6014 a1b2c3d4 0badf00d\n", &v));
  EXPECT_EQ(v.format, 1);
  EXPECT_EQ(v.generated, 1796169600u);
  EXPECT_EQ(v.count, 6014u);
  EXPECT_EQ(v.file_crc, 0xa1b2c3d4u);
  EXPECT_EQ(v.content_crc, 0x0badf00du);
  EXPECT_TRUE(GeoFenceFetch::parseVersionLine("MCRL 1 1 2 3 4", &v));  // no newline
}

TEST(GeoFenceVersionLine, RejectsOthers) {
  GeoFenceFetch::VersionLine v;
  const char* bad[] = {"", "MCRL", "MCRL 2 1 2 3 4", "MCRL 1 1 2 3", "MCRL 1 1 2 3 4 5", "XXXX 1 1 2 3 4",
                       "MCRL 1 x 2 3 4", "<html>404</html>", "MCRL 1 1 2 3 zz"};
  for (const char* s : bad) EXPECT_FALSE(GeoFenceFetch::parseVersionLine(s, &v)) << s;
  EXPECT_FALSE(GeoFenceFetch::parseVersionLine(nullptr, &v));
}

TEST(GeoFenceVersionLine, UrlHelpers) {
  char out[64];
  ASSERT_TRUE(GeoFenceFetch::joinUrl("https://a.b/c", "version.txt", out, sizeof(out)));
  EXPECT_STREQ(out, "https://a.b/c/version.txt");
  ASSERT_TRUE(GeoFenceFetch::joinUrl("https://a.b/c/", "version.txt", out, sizeof(out)));
  EXPECT_STREQ(out, "https://a.b/c/version.txt");
  EXPECT_FALSE(GeoFenceFetch::joinUrl("https://a.b/c", "version.txt", out, 10));
  EXPECT_TRUE(GeoFenceFetch::validBaseUrl(GEOFENCE_DEFAULT_URL));
  EXPECT_FALSE(GeoFenceFetch::validBaseUrl("http://a.b"));
  EXPECT_FALSE(GeoFenceFetch::validBaseUrl("https://"));
  EXPECT_FALSE(GeoFenceFetch::validBaseUrl("https://a b"));
  EXPECT_FALSE(GeoFenceFetch::validBaseUrl(nullptr));
}

// --- the list as it streams in ----------------------------------------------------

TEST(GeoFenceListReceiver, AcceptsAListInAnyChunks) {
  std::vector<uint8_t> list = makeList(5);
  for (size_t chunk : {1u, 7u, 31u, 32u, 33u, 1000u}) {
    GeoFenceFetch::ListReceiver rx;
    rx.begin(GEOFENCE_MAX_LIST_SIZE);
    for (size_t i = 0; i < list.size(); i += chunk) {
      ASSERT_TRUE(rx.feed(&list[i], std::min(chunk, list.size() - i))) << chunk;
    }
    EXPECT_EQ(rx.finish(), GeoFence::LIST_OK) << chunk;
    EXPECT_EQ(rx.fileCrc(), trailer(list));
  }
}

TEST(GeoFenceListReceiver, EmptyList) {
  std::vector<uint8_t> list = makeList(0);
  GeoFenceFetch::ListReceiver rx;
  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  ASSERT_TRUE(rx.feed(list.data(), list.size()));
  EXPECT_EQ(rx.finish(), GeoFence::LIST_OK);
}

TEST(GeoFenceListReceiver, RefusesDamage) {
  std::vector<uint8_t> list = makeList(5);
  GeoFenceFetch::ListReceiver rx;

  std::vector<uint8_t> b = list;
  b[40] ^= 1;
  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  ASSERT_TRUE(rx.feed(b.data(), b.size()));
  EXPECT_EQ(rx.finish(), GeoFence::LIST_ERR_CRC);

  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  ASSERT_TRUE(rx.feed(list.data(), list.size() - 1));
  EXPECT_EQ(rx.finish(), GeoFence::LIST_ERR_LENGTH);

  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  ASSERT_TRUE(rx.feed(list.data(), 20));
  EXPECT_EQ(rx.finish(), GeoFence::LIST_ERR_SHORT);

  b = list;
  b.push_back(0);
  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  EXPECT_FALSE(rx.feed(b.data(), b.size()));
  EXPECT_EQ(rx.finish(), GeoFence::LIST_ERR_LENGTH);
}

TEST(GeoFenceListReceiver, StopsEarlyOnABadHeader) {
  const char html[] = "<!DOCTYPE html><html><body>404 Not Found</body></html>";
  GeoFenceFetch::ListReceiver rx;
  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  EXPECT_FALSE(rx.feed((const uint8_t*)html, sizeof(html)));
  EXPECT_EQ(rx.error(), GeoFence::LIST_ERR_MAGIC);
  EXPECT_EQ(rx.received(), GeoFence::HEADER_SIZE);  // nothing read past the header

  std::vector<uint8_t> big = makeList(5);
  big[12] = 0xff; big[13] = 0xff; big[14] = 0x01;  // ~130k entries, over the limit
  rx.begin(GEOFENCE_MAX_LIST_SIZE);
  EXPECT_FALSE(rx.feed(big.data(), big.size()));
  EXPECT_EQ(rx.error(), GeoFence::LIST_ERR_LENGTH);
}

// --- schedule -------------------------------------------------------------------

TEST(GeoFenceSchedule, Timing) {
  GeoFenceFetch::Schedule s;
  EXPECT_FALSE(s.armed());
  EXPECT_FALSE(s.due(0));
  s.afterBoot(1000);
  EXPECT_FALSE(s.due(1000 + GeoFenceFetch::BOOT_DELAY_MS - 1));
  EXPECT_TRUE(s.due(1000 + GeoFenceFetch::BOOT_DELAY_MS));
  s.afterSuccess(5000);
  EXPECT_FALSE(s.due(5000 + GeoFenceFetch::DAILY_MS - 1));
  EXPECT_TRUE(s.due(5000 + GeoFenceFetch::DAILY_MS));
  s.afterFailure(5000);
  EXPECT_TRUE(s.due(5000 + GeoFenceFetch::RETRY_FAILED_MS));
  s.afterDeferral(5000);
  EXPECT_TRUE(s.due(5000 + GeoFenceFetch::RETRY_DEFERRED_MS));
}

TEST(GeoFenceSchedule, SurvivesMillisWrap) {
  GeoFenceFetch::Schedule s;
  s.afterBoot(0xFFFFFF00u);
  EXPECT_FALSE(s.due(0xFFFFFFF0u));
  EXPECT_FALSE(s.due(0x00000100u));
  EXPECT_TRUE(s.due(0xFFFFFF00u + GeoFenceFetch::BOOT_DELAY_MS));
}

// --- the filter driving a download --------------------------------------------------

TEST_F(FetchTest, FirstFetchAfterTheBootDelay) {
  run("filter geo 52.37 4.9 15");
  geo.loop(&fs, t0);
  geo.loop(&fs, t0 + GeoFenceFetch::BOOT_DELAY_MS - 1);
  EXPECT_EQ(fetcher.starts, 0);
  geo.loop(&fs, t0 + GeoFenceFetch::BOOT_DELAY_MS);
  EXPECT_EQ(fetcher.starts, 1);
  EXPECT_EQ(fetcher.last_url, GEOFENCE_DEFAULT_URL);
  EXPECT_EQ(fetcher.last_crc, 0u);  // no list yet
  EXPECT_EQ(fetcher.last_tmp, GEOFENCE_TMP_FILE);
  EXPECT_EQ(run("filter geo list"), "> Geo: list none, fetch running");
}

TEST_F(FetchTest, InstallsANewList) {
  bootAndStart();
  std::vector<uint8_t> list = makeList(5);
  fetcher.download = list;
  uint32_t t = t0 + GeoFenceFetch::BOOT_DELAY_MS + 4000;
  finish(Fetcher::DOWNLOADED, t);
  EXPECT_EQ(geo.listState(), GeoFenceFilter::LIST_LOADED);
  EXPECT_EQ(geo.list().count(), 5u);
  EXPECT_EQ(fs.raw(GEOFENCE_LIST_FILE), list);  // saved for the next boot
  EXPECT_FALSE(fs.exists(GEOFENCE_TMP_FILE));
  EXPECT_EQ(geo.fetchResult(), GeoFenceFilter::FETCH_NEW);
  EXPECT_EQ(geo.listCrc(), trailer(list));
  EXPECT_EQ(geo.schedule().next(), t + GeoFenceFetch::DAILY_MS);
  EXPECT_EQ(run("filter geo list"), "> Geo: list 5, built 2026-11-30 00:53Z, fetched new 0m ago");
  geo.loop(&fs, t + 3 * 3600000UL);
  EXPECT_EQ(run("filter geo list"), "> Geo: list 5, built 2026-11-30 00:53Z, fetched new 3h ago");
  geo.loop(&fs, t + 5 * 3600000UL);
  EXPECT_EQ(run("filter geo list"), "> Geo: list 5, built 2026-11-30 00:53Z, fetched new 5h ago");
}

TEST_F(FetchTest, PassesTheCurrentChecksumAndKeepsAnUnchangedList) {
  std::vector<uint8_t> list = makeList(3);
  fs.raw(GEOFENCE_LIST_FILE) = list;
  geo.load(&fs);
  bootAndStart();
  EXPECT_EQ(fetcher.last_crc, trailer(list));
  uint32_t t = t0 + GeoFenceFetch::BOOT_DELAY_MS + 1000;
  finish(Fetcher::UNCHANGED, t);
  EXPECT_EQ(geo.fetchResult(), GeoFenceFilter::FETCH_UNCHANGED);
  EXPECT_EQ(geo.list().count(), 3u);
  EXPECT_EQ(geo.schedule().next(), t + GeoFenceFetch::DAILY_MS);
  EXPECT_EQ(run("filter geo list"), "> Geo: list 3, built 2026-11-30 00:53Z, checked 0m ago, unchanged");
}

TEST_F(FetchTest, AFailedDownloadKeepsTheOldList) {
  fs.raw(GEOFENCE_LIST_FILE) = makeList(3);
  geo.load(&fs);
  bootAndStart();
  fetcher.detail = "list HTTP 404";
  uint32_t t = t0 + GeoFenceFetch::BOOT_DELAY_MS + 1000;
  finish(Fetcher::FAILED, t);
  EXPECT_EQ(geo.fetchResult(), GeoFenceFilter::FETCH_FAILED);
  EXPECT_EQ(geo.list().count(), 3u);
  EXPECT_EQ(geo.schedule().next(), t + GeoFenceFetch::RETRY_FAILED_MS);
  EXPECT_EQ(run("filter geo list"), "> Geo: list 3, built 2026-11-30 00:53Z, fetch failed 0m ago: list HTTP 404");
  // and it tries again an hour later
  geo.loop(&fs, t + GeoFenceFetch::RETRY_FAILED_MS);
  EXPECT_EQ(fetcher.starts, 2);
}

TEST_F(FetchTest, ABadDownloadIsDiscarded) {
  std::vector<uint8_t> old_list = makeList(3);
  fs.raw(GEOFENCE_LIST_FILE) = old_list;
  geo.load(&fs);
  bootAndStart();
  std::vector<uint8_t> bad = makeList(5);
  bad[40] ^= 1;
  fetcher.download = bad;
  finish(Fetcher::DOWNLOADED, t0 + GeoFenceFetch::BOOT_DELAY_MS + 1000);
  EXPECT_EQ(geo.fetchResult(), GeoFenceFilter::FETCH_FAILED);
  EXPECT_EQ(geo.list().count(), 3u);
  EXPECT_EQ(fs.raw(GEOFENCE_LIST_FILE), old_list);
  EXPECT_FALSE(fs.exists(GEOFENCE_TMP_FILE));
  EXPECT_NE(run("filter geo list").find("fetch failed 0m ago: new list bad checksum"), std::string::npos);
}

TEST_F(FetchTest, WaitsWhenItCannotStart) {
  run("filter geo 52.37 4.9 15");
  fetcher.accept = false;
  geo.loop(&fs, t0);
  uint32_t t = t0 + GeoFenceFetch::BOOT_DELAY_MS;
  geo.loop(&fs, t);
  EXPECT_EQ(fetcher.starts, 0);
  EXPECT_EQ(geo.fetchResult(), GeoFenceFilter::FETCH_WAITING);
  EXPECT_EQ(run("filter geo list"), "> Geo: list none, fetch waiting: low memory 40k/12k");
  fetcher.accept = true;
  geo.loop(&fs, t + GeoFenceFetch::RETRY_DEFERRED_MS - 1);
  EXPECT_EQ(fetcher.starts, 0);
  geo.loop(&fs, t + GeoFenceFetch::RETRY_DEFERRED_MS);
  EXPECT_EQ(fetcher.starts, 1);
}

TEST_F(FetchTest, NoScheduledFetchWhileOff) {
  geo.loop(&fs, t0);
  geo.loop(&fs, t0 + GeoFenceFetch::BOOT_DELAY_MS);
  EXPECT_EQ(fetcher.starts, 0);
  EXPECT_EQ(run("filter geo list"), "> Geo: list none, not fetched yet");
}

TEST_F(FetchTest, UpdateFetchesNowEvenWhileOff) {
  geo.loop(&fs, t0);
  EXPECT_EQ(run("filter geo update"), "> Geo: download starting; see filter geo list");
  geo.loop(&fs, t0 + 10);
  EXPECT_EQ(fetcher.starts, 1);
  EXPECT_EQ(run("filter geo update"), "> Geo: download already running");
}

TEST_F(FetchTest, UpdateWithoutAFetcher) {
  GeoFenceFilter plain;  // like a build without Wi-Fi
  plain.setFetcher(nullptr);
  char reply[160];
  const char* args[] = {"update"};
  plain.handleCommand(&fs, args, 1, reply, sizeof(reply));
  EXPECT_STREQ(reply, "> Geo: download not supported on this build");
  const char* list_args[] = {"list"};
  plain.handleCommand(&fs, list_args, 1, reply, sizeof(reply));
  EXPECT_STREQ(reply, "> Geo: list none");  // no fetch status
}

TEST_F(FetchTest, UrlCommands) {
  EXPECT_EQ(run("filter geo url"), "> Geo: url " GEOFENCE_DEFAULT_URL);
  EXPECT_EQ(run("filter geo url https://example.org/nl"), "> Geo: url https://example.org/nl");
  EXPECT_EQ(run("filter geo url http://example.org/nl"),
            "> Geo: error url must start with https:// (max 111 chars)");
  bootAndStart();
  EXPECT_EQ(fetcher.last_url, "https://example.org/nl");
  // kept across a reboot
  GeoFenceFilter other;
  other.load(&fs);
  EXPECT_STREQ(other.prefs().url, "https://example.org/nl");
  EXPECT_EQ(run("filter geo url default"), "> Geo: url " GEOFENCE_DEFAULT_URL);
}

TEST_F(FetchTest, LongestStatsReplyStaysWhole) {
  run("filter geo 52.37 4.9 15");
  bootAndStart();
  fetcher.detail = "new list unknown format 0123456789012";
  finish(Fetcher::FAILED, t0 + GeoFenceFetch::BOOT_DELAY_MS + 999UL * 3600000UL);
  char reply[160];
  geo.formatStats(reply, sizeof(reply), true);
  std::string r = reply;
  EXPECT_LT(r.size(), 160u);
  // either the whole download part or the cut mark, never half of it
  bool whole = r.find("fetch failed") != std::string::npos && r.find("0123456789012") != std::string::npos;
  bool marked = r.find("fetch failed") == std::string::npos && r.size() >= 2 && r.substr(r.size() - 2) == " +";
  EXPECT_TRUE(whole || marked) << r;
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
