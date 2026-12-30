// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/browser/app_updater.h"

#include <unistd.h>

#include <array>
#include <utility>

#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/system/sys_info.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "crypto/hash.h"
#include "net/base/load_flags.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/zlib/google/zip.h"
#include "url/gurl.h"

namespace content {

namespace {

constexpr char kReleases[] =
    "https://github.com/theoneand33/KOBrowser/releases/";

// The zip (about 95 MB) and its contents (about 170 MB) at the same time.
constexpr int64_t kSpaceNeeded = 300 * 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("kobrowser_app_updater", R"(
        semantics {
          sender: "KOBrowser updates"
          description: "Finds and downloads new KOBrowser releases."
          trigger: "The user opens the Updates page or taps Download there."
          data: "None."
          destination: OTHER
          destination_other: "GitHub"
        }
        policy {
          cookies_allowed: NO
          setting: "Only runs when the user asks for it."
          policy_exception_justification: "Not a managed browser."
        })");

std::unique_ptr<network::SimpleURLLoader> CreateLoader(
    const std::string& path) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(kReleases + path);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  // A stale list would hide a release, and the zip would evict web pages.
  request->load_flags = net::LOAD_DISABLE_CACHE;
  return network::SimpleURLLoader::Create(std::move(request),
                                          kTrafficAnnotation);
}

// Removes what an earlier attempt left. Returns whether an update fits.
bool PrepareFolder(const base::FilePath& dir) {
  // First, or losing power could leave it next to half a release.
  base::DeleteFile(dir.AppendASCII("ready"));
  sync();
  return base::DeletePathRecursively(dir) && base::CreateDirectory(dir) &&
         base::SysInfo::AmountOfFreeDiskSpace(dir).value_or(0) >= kSpaceNeeded;
}

bool Unpack(const base::FilePath& dir,
            const base::FilePath& zip,
            const std::string& sha256) {
  {
    base::File file(zip, base::File::FLAG_OPEN | base::File::FLAG_READ);
    std::array<uint8_t, crypto::hash::kSha256Size> digest;
    if (!crypto::hash::HashFile(crypto::hash::HashKind::kSha256, &file,
                                digest) ||
        base::HexEncodeLower(digest) != sha256) {
      LOG(ERROR) << "KOBrowser update: checksum mismatch";
      return false;
    }
  }
  if (!zip::Unzip(zip, dir.AppendASCII("new"))) {
    return false;
  }
  base::DeleteFile(zip);
  // The marker must not reach the drive before the files it vouches for.
  sync();
  const bool ok = base::WriteFile(dir.AppendASCII("ready"), "");
  sync();
  return ok;
}

}  // namespace

AppUpdater::AppUpdater(const base::FilePath& app_dir,
                       std::string device,
                       std::string installed_version,
                       scoped_refptr<network::SharedURLLoaderFactory> network,
                       base::RepeatingClosure on_change)
    : dir_(app_dir.AppendASCII("update")),
      device_(std::move(device)),
      network_(std::move(network)),
      on_change_(std::move(on_change)),
      // Exiting doesn't wait for this: run.sh drops an unfinished update.
      io_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN})) {
  status_.installed = std::move(installed_version);
}

AppUpdater::~AppUpdater() = default;

void AppUpdater::SetState(State state, std::string error) {
  status_.state = state;
  status_.error = std::move(error);
  on_change_.Run();
}

void AppUpdater::Check() {
  if (status_.state != State::kIdle && status_.state != State::kUpToDate &&
      status_.state != State::kAvailable) {
    return;
  }
  loader_ = CreateLoader("latest/download/SHA256SUMS");
  loader_->SetTimeoutDuration(base::Seconds(30));
  loader_->DownloadToString(
      network_.get(),
      base::BindOnce(&AppUpdater::OnChecked, weak_factory_.GetWeakPtr()),
      64 * 1024);
  SetState(State::kChecking);
}

void AppUpdater::OnChecked(std::optional<std::string> sums) {
  loader_.reset();
  if (!sums) {
    SetState(State::kIdle,
             "Couldn't reach GitHub. Check the Wi-Fi connection.");
    return;
  }
  const auto release = FindRelease(*sums, device_);
  const auto installed = ParseVersion(status_.installed);
  if (!release || !installed) {
    SetState(State::kIdle, "Couldn't read the list of releases.");
    return;
  }
  release_ = *release;
  status_.latest = release_.version;
  SetState(*ParseVersion(release_.version) > *installed ? State::kAvailable
                                                        : State::kUpToDate);
}

void AppUpdater::Download() {
  if (status_.state != State::kAvailable) {
    return;
  }
  status_.percent = 0;
  SetState(State::kDownloading);
  io_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&PrepareFolder, dir_),
      base::BindOnce(&AppUpdater::OnFolderReady, weak_factory_.GetWeakPtr()));
}

void AppUpdater::OnFolderReady(bool enough_space) {
  if (!enough_space) {
    SetState(State::kAvailable,
             "Couldn't start the download. It needs 300 MB of free storage.");
    return;
  }
  loader_ = CreateLoader("download/v" + release_.version + "/" + release_.file);
  loader_->SetOnResponseStartedCallback(base::BindOnce(
      [](base::WeakPtr<AppUpdater> self, const GURL&,
         const network::mojom::URLResponseHead& head) {
        if (self) {
          self->download_size_ = head.content_length;
        }
      },
      weak_factory_.GetWeakPtr()));
  loader_->SetOnDownloadProgressCallback(base::BindRepeating(
      &AppUpdater::OnProgress, weak_factory_.GetWeakPtr()));
  loader_->DownloadToFile(
      network_.get(),
      base::BindOnce(&AppUpdater::OnDownloaded, weak_factory_.GetWeakPtr()),
      dir_.AppendASCII("release.zip"), kSpaceNeeded);
}

void AppUpdater::OnProgress(uint64_t bytes) {
  if (download_size_ <= 0) {
    return;
  }
  // Every step redraws the page, which is slow on e-ink.
  const int percent = static_cast<int>(bytes * 10 / download_size_) * 10;
  if (percent != status_.percent) {
    status_.percent = percent;
    on_change_.Run();
  }
}

void AppUpdater::OnDownloaded(base::FilePath zip) {
  loader_.reset();
  if (zip.empty()) {
    SetState(State::kAvailable, "The download failed. Try again.");
    return;
  }
  SetState(State::kUnpacking);
  io_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&Unpack, dir_, zip, release_.sha256),
      base::BindOnce(&AppUpdater::OnUnpacked, weak_factory_.GetWeakPtr()));
}

void AppUpdater::OnUnpacked(bool ok) {
  if (ok) {
    SetState(State::kReady);
  } else {
    SetState(State::kAvailable,
             "The download was damaged or couldn't be unpacked. Try again.");
  }
}

void AppUpdater::Cancel() {
  if (status_.state != State::kChecking &&
      status_.state != State::kDownloading) {
    return;
  }
  weak_factory_.InvalidateWeakPtrs();
  loader_.reset();  // also deletes the partial file
  SetState(status_.state == State::kDownloading ? State::kAvailable
                                                : State::kIdle);
}

void AppUpdater::Restart(base::OnceClosure exit) {
  if (status_.state != State::kReady) {
    return;
  }
  io_runner_->PostTaskAndReply(
      FROM_HERE,
      base::BindOnce(
          [](const base::FilePath& marker) { base::WriteFile(marker, ""); },
          dir_.AppendASCII("restart")),
      std::move(exit));
}

}  // namespace content
