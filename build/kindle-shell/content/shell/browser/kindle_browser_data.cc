// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/browser/kindle_browser_data.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/memory_pressure_listener_registry.h"
#include "base/strings/escape.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/shell/browser/shell.h"
#include "content/shell/browser/shell_content_browser_client.h"
#include "net/base/filename_util.h"
#include "net/base/url_util.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/v8_cache_options.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/ozone/platform/fbdev/eink_activity.h"

namespace content {

namespace {

constexpr size_t kMaxHistory = 500;
constexpr base::TimeDelta kSaveDelay = base::Seconds(3);

const char* PageName(KindleBrowserData::Page page) {
  switch (page) {
    case KindleBrowserData::Page::kBookmarks:
      return "bookmarks";
    case KindleBrowserData::Page::kHistory:
      return "history";
    case KindleBrowserData::Page::kSettings:
      return "settings";
    case KindleBrowserData::Page::kUpdates:
      return "updates";
    case KindleBrowserData::Page::kAbout:
      return "about";
    case KindleBrowserData::Page::kLegal:
      return "legal";
  }
  return "about";
}

base::ListValue EntriesToList(const std::vector<KindleBrowserData::Entry>& v) {
  base::ListValue list;
  for (const auto& e : v) {
    list.Append(base::DictValue()
                    .Set("url", e.url.spec())
                    .Set("title", e.title)
                    .Set("time", e.time));
  }
  return list;
}

std::vector<KindleBrowserData::Entry> ListToEntries(const base::ListValue& l) {
  std::vector<KindleBrowserData::Entry> v;
  for (const base::Value& item : l) {
    const base::DictValue* d = item.GetIfDict();
    if (!d) {
      continue;
    }
    KindleBrowserData::Entry e;
    if (const std::string* url = d->FindString("url")) {
      e.url = GURL(*url);
    }
    if (const std::string* title = d->FindString("title")) {
      e.title = base::UTF8ToUTF16(*title);
    }
    e.time = d->FindDouble("time").value_or(0);
    if (e.url.is_valid()) {
      v.push_back(std::move(e));
    }
  }
  return v;
}

std::string ToJson(const base::ValueView& v) {
  return base::WriteJson(v).value_or("null");
}

std::string ReadFile(const base::FilePath& path) {
  base::ScopedAllowBlockingForTesting allow_blocking;  // small, once
  std::string s;
  base::ReadFileToString(path, &s);
  return s;
}

bool WriteFile(const base::FilePath& path, const std::string& data) {
  base::CreateDirectory(path.DirName());
  return base::ImportantFileWriter::WriteFileAtomically(path, data);
}

// A settings form belongs to the page in this window's history. A popup
// can have a different host from its opener.
GURL SettingsTarget(WebContents* contents) {
  auto& controller = contents->GetController();
  for (int i = controller.GetLastCommittedEntryIndex(); i >= 0; --i) {
    const auto& url = controller.GetEntryAtIndex(i)->GetURL();
    if (url.SchemeIsHTTPOrHTTPS()) {
      return url;
    }
  }
  return GURL();
}

double Now() {
  return base::Time::Now().InSecondsFSinceUnixEpoch();
}

// ---------------------------------------------------------------------------
// Pages: plain HTML styled for e-ink, no JavaScript (it may be turned off).

constexpr char kStyle[] = R"(<!doctype html>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width">
<style>
body { font: 18px sans-serif; margin: 0; padding: 4px 16px 32px; color: #000; background: #fff; }
h1 { font-size: 26px; margin: 14px 0 10px; }
h2 { font-size: 20px; margin: 26px 0 6px; }
a { color: #000; }
ul { list-style: none; margin: 0; padding: 0; border-top: 1px solid #000; content-visibility: auto; }
ul + ul { border-top: 0; }
li { display: flex; align-items: center; border-bottom: 1px solid #000; }
li a.go { flex: 1; min-width: 0; display: block; padding: 12px 0; text-decoration: none; }
.t { display: block; font-weight: bold; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.u { display: block; font-size: 14px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.when { font-size: 14px; padding-left: 12px; white-space: nowrap; }
.x { padding: 12px 0 12px 16px; font-size: 15px; }
.btn { display: inline-block; font: inherit; color: #000; background: #fff; border: 2px solid #000;
       border-radius: 6px; padding: 10px 16px; margin: 6px 8px 6px 0; text-decoration: none; }
.day { font-weight: bold; margin: 20px 0 6px; }
.msg { border: 2px solid #000; padding: 10px 12px; margin: 10px 0; font-weight: bold; }
.note { font-size: 14px; margin: 2px 0 8px; }
label { display: block; padding: 9px 0; }
.site-options { margin-left: 36px; }
form:not(:has(input[name=custom]:checked)) .site-options { display: none; }
input { accent-color: #000; }
input[type=radio], input[type=checkbox] { width: 24px; height: 24px; vertical-align: middle; margin: 0 12px 0 0; }
input[type=text] { font: inherit; width: 100%; box-sizing: border-box; padding: 9px; border: 2px solid #000; border-radius: 4px; }
p { line-height: 1.4; }
</style>
)";

std::string Esc(std::string_view s) {
  return base::EscapeForHTML(s);
}
std::string Esc(std::u16string_view s) {
  return base::UTF16ToUTF8(base::EscapeForHTML(s));
}

std::string EntryRow(const KindleBrowserData::Entry& e,
                     const std::string& extra) {
  const std::string url = Esc(e.url.spec());
  return "<li><a class=\"go\" href=\"" + url + "\"><span class=\"t\">" +
         (e.title.empty() ? url : Esc(e.title)) + "</span><span class=\"u\">" +
         url + "</span></a>" + extra + "</li>\n";
}

// A list is laid out only when it comes near the screen (content-visibility),
// so split long ones. 67 px is the height of a row at the normal text size.
constexpr int kRowsPerList = 20;

std::string List(const std::string& rows, int count) {
  return "<ul style=\"contain-intrinsic-height: auto " +
         base::NumberToString(count * 67) + "px\">\n" + rows + "</ul>\n";
}

std::string DayLabel(const base::Time& t) {
  static constexpr const char* kDays[] = {"Sunday",   "Monday", "Tuesday",
                                          "Wednesday", "Thursday", "Friday",
                                          "Saturday"};
  static constexpr const char* kMonths[] = {
      "January", "February", "March",     "April",   "May",      "June",
      "July",    "August",   "September", "October", "November", "December"};
  base::Time::Exploded d, now, yesterday;
  t.LocalExplode(&d);
  base::Time::Now().LocalExplode(&now);
  (base::Time::Now() - base::Days(1)).LocalExplode(&yesterday);
  auto same = [](const base::Time::Exploded& a, const base::Time::Exploded& b) {
    return a.year == b.year && a.month == b.month &&
           a.day_of_month == b.day_of_month;
  };
  if (same(d, now)) {
    return "Today";
  }
  if (same(d, yesterday)) {
    return "Yesterday";
  }
  std::string label = std::string(kDays[d.day_of_week % 7]) + ", " +
                      kMonths[(d.month + 11) % 12] + " " +
                      base::NumberToString(d.day_of_month);
  if (d.year != now.year) {
    label += ", " + base::NumberToString(d.year);
  }
  return label;
}

std::string Radio(const char* name, const std::string& value, bool checked,
                  const std::string& label) {
  return std::string("<label><input type=\"radio\" name=\"") + name +
         "\" value=\"" + value + "\"" + (checked ? " checked" : "") + ">" +
         label + "</label>\n";
}

std::string Checkbox(const char* name, bool checked, const std::string& label) {
  return std::string("<label><input type=\"checkbox\" name=\"") + name +
         "\" value=\"1\"" + (checked ? " checked" : "") + ">" + label +
         "</label>\n";
}

std::string Button(const char* href, const char* label) {
  return std::string("<p><a class=\"btn\" href=\"") + href + "\">" + label +
         "</a></p>\n";
}

std::string UpdateHtml(const AppUpdater::Status& status) {
  using State = AppUpdater::State;
  std::string h = "<p>Installed version: " + Esc(status.installed) + "</p>\n";
  if (!status.error.empty()) {
    h += "<div class=\"msg\">" + Esc(status.error) + "</div>\n";
  }
  const std::string latest = "<b>KOBrowser " + Esc(status.latest) + "</b>";
  switch (status.state) {
    case State::kIdle:
      h += Button("updates.html?check=1", "Check again");
      break;
    case State::kChecking:
      h += "<p>Checking for a new version…</p>\n" +
           Button("updates.html?cancel=1", "Cancel");
      break;
    case State::kUpToDate:
      h += "<p>You have the latest version.</p>\n" +
           Button("updates.html?check=1", "Check again");
      break;
    case State::kAvailable:
      h += "<p>" + latest + " is available.</p>\n" +
           Button("updates.html?download=1", "<b>Download</b>") +
           "<p class=\"note\">About 95 MB. Bookmarks, settings and logins are "
           "kept.</p>\n";
      break;
    case State::kDownloading:
      h += "<p>Downloading " + latest + ": " +
           base::NumberToString(status.percent) + "%</p>\n" +
           Button("updates.html?cancel=1", "Cancel") +
           "<p class=\"note\">You can go on browsing. Exiting stops the "
           "download.</p>\n";
      break;
    case State::kUnpacking:
      h += "<p>Checking and unpacking " + latest +
           "…</p>\n<p class=\"note\">This can take a few minutes. "
           "Exiting discards the download.</p>\n";
      break;
    case State::kReady:
      h += "<p>" + latest + " is ready to install.</p>\n" +
           Button("updates.html?restart=1", "<b>Restart now</b>") +
           "<p class=\"note\">Or keep browsing: it is installed the next time "
           "you start KOBrowser. That start takes longer.</p>\n";
      break;
  }
  return h;
}

constexpr char kAboutText[] = R"(
<p>A real web browser for e-readers: the Chromium web engine (Blink and
V8), drawing straight to the e-ink screen. It runs on jailbroken Kindles and
on Kobo readers.</p>
<h2>Tips</h2>
<p>Tap a text box to type; the keyboard's <b>Hide</b> key closes it.
Its arrow keys move the cursor.<br>
Links that open a new window: tap the back button to return to the page
you came from.<br>
Bigger text, no images or no JavaScript: menu, <b>Browser settings</b>.</p>
)";

constexpr char kLegalText[] = R"(
<h2>KOBrowser</h2>
<p>Copyright The KOBrowser Authors. Licensed under the BSD 3-Clause
license.</p>
<h2>Chromium</h2>
<p>Copyright The Chromium Authors. Licensed under the BSD 3-Clause license.
Chromium includes third-party software under their own licenses (MIT, BSD,
Apache 2.0, LGPL, MPL and others); see the LICENSE files in the Chromium
source tree at https://source.chromium.org/chromium.</p>
<h2>FBInk</h2>
<p>E-ink screen refresh uses FBInk, copyright NiLuJe, licensed under the GNU
General Public License version 3 or later. Source code:
https://github.com/NiLuJe/FBInk</p>
<h2>EasyList</h2>
<p>The ad blocker's list is made from EasyList and EasyPrivacy, copyright The
EasyList authors (https://easylist.to/), licensed under the Creative Commons
Attribution-ShareAlike License version 3.0 or later.</p>
<h2>GNU C Library</h2>
<p>The bundled C library is licensed under the GNU Lesser General Public
License version 2.1 or later. Source code: https://sourceware.org/glibc/</p>
<h2>Fonts</h2>
<p>Text is drawn with the fonts already on the device (KOReader's and the
system's), under their own licenses.</p>
<h2>No warranty</h2>
<p>This software is provided "as is", without warranty of any kind.</p>
)";

}  // namespace

// static
KindleBrowserData* KindleBrowserData::Get() {
  static base::NoDestructor<KindleBrowserData> data;
  return data.get();
}

KindleBrowserData::KindleBrowserData() = default;
KindleBrowserData::~KindleBrowserData() = default;

void KindleBrowserData::Init(BrowserContext* context,
                             base::RepeatingClosure exit) {
  if (context_) {
    return;
  }
  context_ = context;
  exit_ = std::move(exit);
  dir_ = context->GetPath().AppendASCII("kindle");
  io_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN});
  Load();
  ApplyZoom();
  const char* app_dir = std::getenv("KOBROWSER_DIR");
  const char* device = std::getenv("KOBROWSER_DEVICE");
  const char* version = std::getenv("KOBROWSER_VERSION");
  if (app_dir && device && version) {
    updater_ = std::make_unique<AppUpdater>(
        base::FilePath(app_dir), device, version,
        context_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess(),
        base::BindRepeating(&KindleBrowserData::OnUpdateStatusChanged,
                            base::Unretained(this)));
  }
  if (ui::LowMemoryProfile()) {
    SampleMemory();
  }
}

base::CallbackListSubscription KindleBrowserData::WatchMemoryWarning(
    base::RepeatingCallback<void(bool)> show) {
  show.Run(memory_budget_.level() == MemoryBudget::Level::kCritical);
  return memory_warnings_.Add(std::move(show));
}

void KindleBrowserData::CheckMemoryOnLoad() {
  // Don't wait for the idle interval when a new navigation starts.
  // A stopped timer means the monitor is disabled or a read is in flight.
  if (memory_timer_.IsRunning()) {
    memory_timer_.Stop();
    SampleMemory();
  }
}

base::CallbackListSubscription KindleBrowserData::WatchSettings(
    base::RepeatingClosure changed) {
  return settings_changed_.Add(std::move(changed));
}

void KindleBrowserData::SampleMemory() {
  // Keep procfs reads off the UI thread and only one sample in flight.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce([]() -> std::optional<unsigned> {
        std::string info;
        if (!base::ReadFileToString(base::FilePath("/proc/meminfo"), &info)) {
          return {};
        }
        return AvailableKiB(info);
      }),
      base::BindOnce(&KindleBrowserData::OnMemorySample, base::Unretained(this)));
}

void KindleBrowserData::OnMemorySample(std::optional<unsigned> available_kib) {
  if (!available_kib) {
    LOG(WARNING) << "KOBrowser: MemAvailable unavailable, stopping monitor";
    return;
  }
  using Level = MemoryBudget::Level;
  const auto previous = memory_budget_.level();
  const auto level = memory_budget_.Update(*available_kib);
  if (level != previous) {
    auto pressure = base::MEMORY_PRESSURE_LEVEL_NONE;
    if (level == Level::kCritical) {
      pressure = base::MEMORY_PRESSURE_LEVEL_CRITICAL;
    } else if (level == Level::kModerate) {
      pressure = base::MEMORY_PRESSURE_LEVEL_MODERATE;
    }
    LOG(WARNING) << "KOBrowser: pressure=" << static_cast<int>(pressure)
                 << " available_kib=" << *available_kib;
    base::MemoryPressureListenerRegistry::NotifyMemoryPressure(pressure);
    memory_warnings_.Notify(level == Level::kCritical);
  }
  const bool idle = ui::eink_activity.Get() == ui::EinkActivity::State::kReading;
  const auto interval = base::Seconds(idle && level == Level::kNormal ? 8 : 2);
  memory_timer_.Start(FROM_HERE, interval, this, &KindleBrowserData::SampleMemory);
}

void KindleBrowserData::Load() {
  settings_.lite = ui::LowMemoryProfile();
  if (auto d = base::JSONReader::ReadDict(
          ReadFile(dir_.AppendASCII("settings.json")), base::JSON_PARSE_RFC)) {
    if (const std::string* home = d->FindString("home")) {
      settings_.home = *home;
    }
    settings_.zoom = std::clamp(d->FindInt("zoom").value_or(100), 50, 300);
    settings_.mobile = d->FindBool("mobile").value_or(true);
    settings_.javascript = d->FindBool("javascript").value_or(true);
    settings_.images = d->FindBool("images").value_or(true);
    settings_.block_ads = d->FindBool("block_ads").value_or(true);
    settings_.lite = d->FindBool("lite").value_or(settings_.lite);
    settings_.page_buttons = d->FindBool("page_buttons").value_or(true);
    if (const auto* sites = d->FindDict("sites")) {
      for (auto [host, value] : *sites) {
        if (const auto* site = value.GetIfDict()) {
          settings_.sites[std::string(host)] = {
              site->FindBool("javascript").value_or(true),
              site->FindBool("images").value_or(true),
              site->FindBool("block_ads").value_or(settings_.block_ads)};
        }
      }
    }
  }
  if (auto l = base::JSONReader::ReadList(
          ReadFile(dir_.AppendASCII("bookmarks.json")), base::JSON_PARSE_RFC)) {
    bookmarks_ = ListToEntries(*l);
  }
  if (auto l = base::JSONReader::ReadList(
          ReadFile(dir_.AppendASCII("history.json")), base::JSON_PARSE_RFC)) {
    history_ = ListToEntries(*l);
  }
}

void KindleBrowserData::ScheduleSave() {
  save_timer_.Start(FROM_HERE, kSaveDelay,
                    base::BindOnce(&KindleBrowserData::SaveHistory,
                                   base::Unretained(this)));
}

void KindleBrowserData::SaveSettings(const Settings& previous) {
  if (settings_ == previous) {
    return;
  }
  base::DictValue settings;
  settings.Set("home", settings_.home);
  settings.Set("zoom", settings_.zoom);
  settings.Set("mobile", settings_.mobile);
  settings.Set("javascript", settings_.javascript);
  settings.Set("images", settings_.images);
  settings.Set("block_ads", settings_.block_ads);
  settings.Set("lite", settings_.lite);
  settings.Set("page_buttons", settings_.page_buttons);
  base::DictValue sites;
  for (const auto& [host, site] : settings_.sites) {
    sites.Set(host, base::DictValue()
                        .Set("javascript", site.javascript)
                        .Set("images", site.images)
                        .Set("block_ads", site.block_ads));
  }
  settings.Set("sites", std::move(sites));
  auto save = [](base::FilePath path, std::string data) {
    WriteFile(path, data);
  };
  io_runner_->PostTask(FROM_HERE, base::BindOnce(save,
      dir_.AppendASCII("settings.json"), ToJson(settings)));
  if (settings_.home != previous.home) {
    io_runner_->PostTask(FROM_HERE, base::BindOnce(save,
        dir_.AppendASCII("home.txt"), settings_.home));
  }
}

namespace {
void SaveEntries(const base::FilePath& path,
                 std::vector<KindleBrowserData::Entry> entries) {
  WriteFile(path, ToJson(EntriesToList(entries)));
}
}  // namespace

void KindleBrowserData::SaveBookmarks() {
  io_runner_->PostTask(FROM_HERE, base::BindOnce(&SaveEntries,
      dir_.AppendASCII("bookmarks.json"), bookmarks_));
}

void KindleBrowserData::SaveHistory() {
  save_timer_.Stop();
  io_runner_->PostTask(FROM_HERE, base::BindOnce(&SaveEntries,
      dir_.AppendASCII("history.json"), history_));
}

void KindleBrowserData::Flush() {
  if (save_timer_.IsRunning()) {
    SaveHistory();
  }
}

void KindleBrowserData::OnUpdateStatusChanged() {
  ++update_revision_;
  for (Shell* shell : Shell::windows()) {
    WebContents* contents = shell->web_contents();
    const GURL& url = contents->GetLastCommittedURL();
    if (IsOwnPage(url) && url.ExtractFileName() == "updates.html") {
      ShowPage(contents, Page::kUpdates, true);
    }
  }
}

void KindleBrowserData::ApplyZoom() {
  HostZoomMap::GetDefaultForBrowserContext(context_)->SetDefaultZoomLevel(
      blink::ZoomFactorToZoomLevel(settings_.zoom / 100.0));
}

void KindleBrowserData::ClearBrowsingData() {
  context_->GetBrowsingDataRemover()->Remove(
      base::Time(), base::Time::Max(),
      BrowsingDataRemover::DATA_TYPE_ON_STORAGE_PARTITION,
      BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB |
          BrowsingDataRemover::ORIGIN_TYPE_PROTECTED_WEB);
}

GURL KindleBrowserData::HomeUrl() const {
  if (!settings_.home.empty()) {
    return GURL(settings_.home);
  }
  const char* fallback = std::getenv("KOBROWSER_HOME_DEFAULT");
  return fallback ? GURL(fallback) : GURL();
}

const std::string& KindleBrowserData::MobileUserAgent() {
  if (mobile_ua_.empty()) {
    // "Mozilla/5.0 (X11; Linux armv7l) AppleWebKit/537.36 (KHTML, like Gecko)
    //  Chrome/N.0.0.0 Safari/537.36" -> the same as Chrome on Android.
    std::string ua = ShellContentBrowserClient::Get()->GetUserAgent();
    const size_t open = ua.find('(');
    const size_t close = ua.find(')', open);
    if (open != std::string::npos && close != std::string::npos) {
      ua.replace(open + 1, close - open - 1, "Linux; Android 10; K");
    }
    const size_t safari = ua.rfind(" Safari/");
    if (safari != std::string::npos) {
      ua.insert(safari, " Mobile");
    }
    mobile_ua_ = ua;
  }
  return mobile_ua_;
}

void KindleBrowserData::RecordVisit(const GURL& url,
                                    const std::u16string& title) {
  if (!history_.empty() && history_.back().url == url) {
    history_.back().time = Now();
  } else {
    history_.push_back({url, title, Now()});
    if (history_.size() > kMaxHistory) {
      history_.erase(history_.begin(),
                     history_.begin() + (history_.size() - kMaxHistory));
    }
  }
  ScheduleSave();
}

void KindleBrowserData::UpdateTitle(const GURL& url,
                                    const std::u16string& title) {
  if (!title.empty() && !history_.empty() && history_.back().url == url &&
      history_.back().title != title) {
    history_.back().title = title;
    ScheduleSave();
  }
}

bool KindleBrowserData::IsBookmarked(const GURL& url) const {
  return std::ranges::any_of(bookmarks_,
                             [&](const Entry& e) { return e.url == url; });
}

void KindleBrowserData::ToggleBookmark(const GURL& url,
                                       const std::u16string& title) {
  if (!url.is_valid() || IsOwnPage(url)) {
    return;
  }
  auto it = std::ranges::find_if(bookmarks_,
                                 [&](const Entry& e) { return e.url == url; });
  if (it != bookmarks_.end()) {
    bookmarks_.erase(it);
  } else {
    bookmarks_.push_back({url, title, Now()});
  }
  SaveBookmarks();
}

bool KindleBrowserData::IsOwnPage(const GURL& url) const {
  base::FilePath path;
  return context_ && url.SchemeIsFile() && net::FileURLToFilePath(url, &path) &&
         dir_.AppendASCII("pages").IsParent(path);
}

std::string KindleBrowserData::PageData::Html() const {
  static constexpr const char* kTitles[] = {
      "Bookmarks", "History", "Browser settings", "Updates",
      "About this browser", "Legal"};
  const char* title = kTitles[static_cast<int>(page)];
  std::string h = std::string(kStyle) + "<title>" + title + "</title>\n<h1>" +
                  title + "</h1>\n";
  if (!message.empty()) {
    h += "<div class=\"msg\">" + Esc(message) +
         "</div>\n";
  }

  switch (page) {
    case Page::kBookmarks:
      if (entries.empty()) {
        h += "<p>No bookmarks yet. To add one, open a page, tap the menu "
             "button and choose <b>Bookmark this page</b>.</p>";
        break;
      }
      for (size_t i = entries.size(); i > 0;) {
        std::string rows;
        int count = 0;
        for (; i > 0 && count < kRowsPerList; ++count) {
          --i;
          rows += EntryRow(entries[i],
                           "<a class=\"x\" href=\"bookmarks.html?del=" +
                               base::NumberToString(i) + "\">Remove</a>");
        }
        h += List(rows, count);
      }
      break;

    case Page::kHistory: {
      if (entries.empty()) {
        h += "<p>No pages visited yet.</p>";
        break;
      }
      h += "<a class=\"btn\" href=\"history.html?clear=1\">Clear history</a>\n";
      std::string day, rows;
      int count = 0;
      for (size_t i = entries.size(); i-- > 0;) {
        const base::Time t =
            base::Time::FromSecondsSinceUnixEpoch(entries[i].time);
        const std::string label = DayLabel(t);
        if (count == kRowsPerList || (count > 0 && label != day)) {
          h += List(rows, count);
          rows.clear();
          count = 0;
        }
        if (label != day) {
          h += "<div class=\"day\">" + label + "</div>\n";
          day = label;
        }
        base::Time::Exploded e;
        t.LocalExplode(&e);
        rows += EntryRow(entries[i],
                         base::StringPrintf("<span class=\"when\">%02d:%02d</span>",
                                            e.hour, e.minute));
        ++count;
      }
      h += List(rows, count);
      break;
    }

    case Page::kSettings: {
      h += "<form action=\"settings.html\" method=\"get\">\n"
           "<input type=\"hidden\" name=\"save\" value=\"1\">\n"
           "<h2>Home page</h2>\n"
           "<input type=\"text\" name=\"home\" inputmode=\"url\" "
           "autocomplete=\"off\" value=\"" +
           Esc(settings.home) + "\">\n";
      if (current.SchemeIsHTTPOrHTTPS()) {
        h += "<p class=\"note\">The page you were on: " + Esc(current.spec()) +
             "</p><a class=\"btn\" href=\"settings.html?usecurrent=1\">Use "
             "that page</a>\n";
      }
      h += "<h2>Text size</h2>\n";
      for (int z : {100, 125, 150, 175, 200}) {
        h += Radio("zoom", base::NumberToString(z), z == settings.zoom,
                   base::NumberToString(z) + "%" +
                       (z == 100 ? " (normal)" : ""));
      }
      h += "<h2>Toolbar</h2>\n" +
           Checkbox("pagebuttons", settings.page_buttons,
                    "Show the page up and down arrows");
      h += "<h2>Pages</h2>\n" +
           Checkbox("js", settings.javascript, "JavaScript") +
           "<p class=\"note\">Off: faster, but many sites stop working.</p>\n" +
           Checkbox("img", settings.images, "Show images") +
           Checkbox("ads", settings.block_ads, "Block ads and trackers") +
           "<p class=\"note\">If a site doesn't work, open it, come back here "
           "and turn this off for that site only.</p>\n" +
           Checkbox("lite", settings.lite, "Lite Mode") +
           "<p class=\"note\">Load images near the screen and use local "
           "fonts.</p>\n";
      if (current.SchemeIsHTTPOrHTTPS()) {
        const auto site = settings.For(current);
        h += "<h2>" + Esc(current.host()) + "</h2>\n" +
             Checkbox("custom", settings.sites.contains(current.host()),
                      "Use separate settings for this site") +
             "<div class=\"site-options\">" +
             Checkbox("sitejs", site.javascript, "JavaScript on this site") +
             Checkbox("siteimg", site.images, "Images on this site") +
             Checkbox("siteads", site.block_ads,
                      "Block ads and trackers on this site") +
             "</div>";
      }
      h += std::string("<h2>Websites</h2>\n") +
           Radio("ua", "mobile", settings.mobile,
                 "Mobile versions (lighter, faster)") +
           Radio("ua", "desktop", !settings.mobile, "Desktop versions") +
           "<p><button class=\"btn\" type=\"submit\"><b>Save</b></button></p>\n"
           "</form>\n"
           "<h2>Privacy</h2>\n"
           "<a class=\"btn\" href=\"settings.html?clear=data\">Clear cookies "
           "and cache</a>\n"
           "<p class=\"note\">Clearing cookies signs you out of websites.</p>\n"
           "<a class=\"btn\" href=\"settings.html?clear=history\">Clear "
           "history</a>\n";
      break;
    }

    case Page::kUpdates:
      h += UpdateHtml(update);
      break;

    case Page::kAbout: {
      std::string version;
      const size_t chrome = ua.find("Chrome/");
      if (chrome != std::string::npos) {
        version = ua.substr(chrome + 7, ua.find(' ', chrome) - chrome - 7);
      }
      h += "<p><b>KOBrowser</b>, built on Chromium " + Esc(version) + "</p>" +
           kAboutText +
           "<h2>Details</h2>\n<p class=\"note\" style=\"word-break: "
           "break-all\">User agent: " +
           Esc(ua) + "<br>Data folder: " +
           Esc(profile) + "</p>\n";
      break;
    }

    case Page::kLegal:
      h += kLegalText;
      break;
  }
  return h;
}

void KindleBrowserData::ShowPage(WebContents* contents, Page page, bool replace) {
  const GURL current = contents->GetLastCommittedURL();
  PageData data;
  data.page = page;
  data.message = std::exchange(message_, std::string());
  if (page == Page::kSettings) {
    data.settings = settings_;
    data.current = SettingsTarget(contents);
  } else if (page == Page::kHistory) {
    data.entries = history_;
  } else if (page == Page::kBookmarks) {
    data.entries = bookmarks_;
  } else if (page == Page::kUpdates && updater_) {
    data.update = updater_->status();
  } else if (page == Page::kAbout) {
    data.ua = settings_.mobile ? MobileUserAgent()
                               : ShellContentBrowserClient::Get()->GetUserAgent();
    data.profile = context_->GetPath().AsUTF8Unsafe();
  }
  const auto path = dir_.AppendASCII("pages").AppendASCII(
      std::string(PageName(page)) + ".html");
  io_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce([](base::FilePath path, PageData data) {
        return WriteFile(path, data.Html());
      }, path, std::move(data)),
      base::BindOnce([](base::WeakPtr<WebContents> wc, GURL current,
                        GURL url, bool replace, int update_revision,
                        bool written) {
        if (!wc || !written || wc->GetLastCommittedURL() != current ||
            wc->GetController().GetPendingEntry()) {
          return;
        }
        auto& controller = wc->GetController();
        const int i = controller.GetLastCommittedEntryIndex();
        if (replace && i > 0 && controller.GetEntryAtIndex(i - 1)->GetURL() == url) {
          controller.RemoveEntryAtIndex(i - 1);
        }
        NavigationController::LoadURLParams params(url);
        params.should_replace_current_entry = replace;
        params.transition_type = ui::PAGE_TRANSITION_AUTO_TOPLEVEL;
        Get()->shown_update_revision_ = update_revision;
        controller.LoadURLWithParams(params);
      }, contents->GetWeakPtr(), current, net::FilePathToFileURL(path), replace,
         page == Page::kUpdates ? update_revision_ : shown_update_revision_));
}

KindleBrowserData::Site KindleBrowserData::Settings::For(const GURL& url) const {
  if (url.SchemeIsHTTPOrHTTPS()) {
    auto it = sites.find(url.host());
    if (it != sites.end()) {
      return it->second;
    }
  }
  return *this;
}

void KindleBrowserData::ApplyWebPreferences(WebContents* web_contents,
                                             const GURL& url) {
  auto prefs = web_contents->GetOrCreateWebPreferences();
  if (ConfigurePreferences(url, prefs)) {
    web_contents->SetWebPreferences(prefs);
  }
}

bool KindleBrowserData::ConfigurePreferences(
    const GURL& url, blink::web_pref::WebPreferences& prefs) const {
  const auto site = settings_.For(url);
  using Animation = blink::mojom::ImageAnimationPolicy;
  using Update = blink::mojom::OutputDeviceUpdateAbilityType;
  bool changed = false;
  auto update = [&changed](auto& pref, auto value) {
    if (pref != value) {
      pref = value;
      changed = true;
    }
  };
  update(prefs.javascript_enabled, site.javascript);
  update(prefs.images_enabled, site.images);
  update(prefs.block_ads, site.block_ads);
  update(prefs.data_saver_enabled, settings_.lite);
  update(prefs.remote_fonts_enabled, !settings_.lite);
  update(prefs.prefers_reduced_motion, true);
  update(prefs.prefers_reduced_transparency, true);
  update(prefs.animation_policy, Animation::kImageAnimationPolicyNoAnimation);
  update(prefs.lazy_load_enabled, true);
  update(prefs.output_device_update_ability_type, Update::kSlowType);
  // Keep compiled scripts from the first visit on. By default they are saved
  // on the second visit and used on the third.
  update(prefs.v8_cache_options,
         blink::mojom::V8CacheOptions::kCodeWithoutHeatCheck);
  return changed;
}

void KindleBrowserData::HandleNavigation(WebContents* web_contents,
                                         const GURL& url) {
  if (url.SchemeIsHTTPOrHTTPS()) {
    RecordVisit(url, web_contents->GetTitle());
    return;
  }
  if (!IsOwnPage(url)) {
    return;
  }
  if (!url.has_query()) {
    // ShowPage() gives way to a pending navigation, so the status can change
    // while this page loads. Going back can also show an old one.
    if (url.ExtractFileName() == "updates.html" &&
        shown_update_revision_ != update_revision_) {
      ShowPage(web_contents, Page::kUpdates, true);
    }
    return;
  }

  Page page = Page::kAbout;
  const std::string name = url.ExtractFileName();
  for (Page p : {Page::kBookmarks, Page::kHistory, Page::kSettings,
                 Page::kUpdates, Page::kAbout, Page::kLegal}) {
    if (name == std::string(PageName(p)) + ".html") {
      page = p;
    }
  }

  const GURL target = SettingsTarget(web_contents);
  std::string del, clear, home, zoom, ua;
  bool save = false, js = false, img = false, use_current = false;
  bool ads = false, lite = false, page_buttons = false;
  bool custom = false, site_js = false, site_images = false, site_ads = false;
  bool check = false, download = false, cancel = false, restart = false;
  for (net::QueryIterator it(url); !it.IsAtEnd(); it.Advance()) {
    const std::string_view key = it.GetKey();
    const std::string& value = it.GetUnescapedValue();
    if (key == "del") {
      del = value;
    } else if (key == "clear") {
      clear = value;
    } else if (key == "save") {
      save = true;
    } else if (key == "home") {
      home = value;
    } else if (key == "zoom") {
      zoom = value;
    } else if (key == "ua") {
      ua = value;
    } else if (key == "js") {
      js = true;
    } else if (key == "img") {
      img = true;
    } else if (key == "ads") {
      ads = true;
    } else if (key == "lite") {
      lite = true;
    } else if (key == "pagebuttons") {
      page_buttons = true;
    } else if (key == "custom") {
      custom = true;
    } else if (key == "sitejs") {
      site_js = true;
    } else if (key == "siteimg") {
      site_images = true;
    } else if (key == "siteads") {
      site_ads = true;
    } else if (key == "usecurrent") {
      use_current = true;
    } else if (key == "check") {
      check = true;
    } else if (key == "download") {
      download = true;
    } else if (key == "cancel") {
      cancel = true;
    } else if (key == "restart") {
      restart = true;
    }
  }

  if (page == Page::kBookmarks && !del.empty()) {
    size_t i;
    if (base::StringToSizeT(del, &i) && i < bookmarks_.size()) {
      bookmarks_.erase(bookmarks_.begin() + i);
      SaveBookmarks();
    }
  } else if (page == Page::kHistory && !clear.empty()) {
    history_.clear();
    SaveHistory();
  } else if (page == Page::kSettings && save) {
    const Settings previous = settings_;
    if (!home.empty() && !GURL(home).has_scheme()) {
      home = "https://" + home;
    }
    if (home.empty() || GURL(home).is_valid()) {
      settings_.home = home;
    }
    int z;
    if (base::StringToInt(zoom, &z)) {
      settings_.zoom = std::clamp(z, 50, 300);
    }
    settings_.mobile = ua != "desktop";
    settings_.javascript = js;
    settings_.images = img;
    settings_.block_ads = ads;
    settings_.lite = lite;
    settings_.page_buttons = page_buttons;
    if (target.SchemeIsHTTPOrHTTPS()) {
      const std::string host(target.host());
      if (custom) {
        settings_.sites[host] = {site_js, site_images, site_ads};
      } else {
        settings_.sites.erase(host);
      }
    }
    ApplyZoom();
    for (Shell* shell : Shell::windows()) {
      auto* contents = shell->web_contents();
      ApplyWebPreferences(contents, contents->GetLastCommittedURL());
    }
    SaveSettings(previous);
    settings_changed_.Notify();
    message_ = "Saved.";
  } else if (page == Page::kSettings && use_current &&
             target.is_valid()) {
    const Settings previous = settings_;
    settings_.home = target.spec();
    SaveSettings(previous);
    message_ = "Home page set.";
  } else if (page == Page::kSettings && clear == "data") {
    ClearBrowsingData();
    message_ = "Cookies and cache cleared.";
  } else if (page == Page::kSettings && clear == "history") {
    history_.clear();
    SaveHistory();
    message_ = "History cleared.";
  } else if (page == Page::kUpdates && updater_) {
    if (check) {
      updater_->Check();
    } else if (download) {
      updater_->Download();
    } else if (cancel) {
      updater_->Cancel();
    } else if (restart) {
      updater_->Restart(exit_);
    }
  }

  ShowPage(web_contents, page, true);
}

}  // namespace content
