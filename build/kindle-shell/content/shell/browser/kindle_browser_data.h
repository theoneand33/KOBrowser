// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// kindle patch: bookmarks, history and settings for the e-reader toolbar, and
// the local pages that show them (file:// pages in <user-data-dir>/kindle/).
// The pages are plain HTML (they work with JavaScript turned off) and act
// through links and forms whose URL query (bookmarks.html?del=3, ...)
// HandleNavigation() picks up once such a URL commits.

#ifndef CONTENT_SHELL_BROWSER_KINDLE_BROWSER_DATA_H_
#define CONTENT_SHELL_BROWSER_KINDLE_BROWSER_DATA_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/timer/timer.h"
#include "content/shell/browser/app_updater.h"
#include "content/shell/browser/memory_budget.h"
#include "url/gurl.h"

namespace base {
class SequencedTaskRunner;
}

namespace blink::web_pref {
struct WebPreferences;
}

namespace content {

class BrowserContext;
class WebContents;

class KindleBrowserData {
 public:
  enum class Page { kBookmarks, kHistory, kSettings, kUpdates, kAbout, kLegal };

  struct Entry {
    GURL url;
    std::u16string title;
    double time = 0;  // seconds since the epoch
  };

  struct Site {
    bool javascript = true;
    bool images = true;
    bool block_ads = true;
    bool operator==(const Site&) const = default;
  };

  struct Settings : Site {
    std::string home;
    int zoom = 100;     // percent
    bool mobile = true; // mobile user agent
    bool lite = false;
    bool page_buttons = true;  // page up and down on the toolbar
    std::map<std::string, Site, std::less<>> sites;
    bool operator==(const Settings&) const = default;
    Site For(const GURL& url) const;
  };

  static KindleBrowserData* Get();

  // Loads the saved data on first use and applies the zoom setting. |exit|
  // closes the browser.
  void Init(BrowserContext* context, base::RepeatingClosure exit);

  // Null when the browser wasn't started by run.sh, which installs updates.
  AppUpdater* updater() { return updater_.get(); }

  void CheckMemoryOnLoad();
  base::CallbackListSubscription WatchMemoryWarning(
      base::RepeatingCallback<void(bool)> show);

  const Settings& settings() const { return settings_; }

  // Runs |changed| whenever the user saves the settings page.
  base::CallbackListSubscription WatchSettings(base::RepeatingClosure changed);

  // The home page from the settings, or run.sh's default when none is set.
  // Invalid when there is neither.
  GURL HomeUrl() const;

  // The mobile user agent, derived from content_shell's own.
  const std::string& MobileUserAgent();

  bool ConfigurePreferences(const GURL& url,
                            blink::web_pref::WebPreferences& prefs) const;
  void ApplyWebPreferences(WebContents* web_contents, const GURL& url);

  // History.
  void RecordVisit(const GURL& url, const std::u16string& title);
  void UpdateTitle(const GURL& url, const std::u16string& title);

  // Bookmarks.
  bool IsBookmarked(const GURL& url) const;
  void ToggleBookmark(const GURL& url, const std::u16string& title);

  // Writes pending changes now (before exiting).
  void Flush();

  // Generate and write on the profile sequence, then navigate on the UI thread.
  void ShowPage(WebContents* contents, Page page, bool replace = false);

  // True for URLs of our own pages.
  bool IsOwnPage(const GURL& url) const;

  // Called when |url| committed in |web_contents|: runs the command in the
  // query of one of our pages, then reloads that page without it.
  void HandleNavigation(WebContents* web_contents, const GURL& url);

 private:
  friend class base::NoDestructor<KindleBrowserData>;
  KindleBrowserData();
  ~KindleBrowserData();

  void Load();
  void SampleMemory();
  void OnMemorySample(std::optional<unsigned> available_kib);
  base::RepeatingCallbackList<void(bool)> memory_warnings_;
  base::RepeatingClosureList settings_changed_;
  MemoryBudget memory_budget_;
  base::OneShotTimer memory_timer_;
  void ScheduleSave();
  void ApplyZoom();
  void ClearBrowsingData();
  void OnUpdateStatusChanged();
  struct PageData {
    Page page;
    GURL current;
    Settings settings;
    std::vector<Entry> entries;
    std::string message;
    std::string ua;
    std::string profile;
    AppUpdater::Status update;
    std::string Html() const;
  };
  void SaveSettings(const Settings& previous);
  void SaveBookmarks();
  void SaveHistory();

  raw_ptr<BrowserContext> context_ = nullptr;
  base::RepeatingClosure exit_;
  std::unique_ptr<AppUpdater> updater_;
  // Counts status changes, to tell whether the page on screen is current.
  int update_revision_ = 0;
  int shown_update_revision_ = 0;
  base::FilePath dir_;
  Settings settings_;
  std::vector<Entry> bookmarks_;
  std::vector<Entry> history_;  // oldest first
  std::string message_;         // one-shot notice for the next page
  std::string mobile_ua_;
  base::OneShotTimer save_timer_;
  scoped_refptr<base::SequencedTaskRunner> io_runner_;
};

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_KINDLE_BROWSER_DATA_H_
