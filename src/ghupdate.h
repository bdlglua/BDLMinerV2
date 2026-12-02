// Firmware updates from the GitHub releases of GITHUB_REPO. The latest C++
// release follows the configured channel. Rust releases are a separate,
// explicitly requested dashboard migration and are never installed automatically.
#pragma once

#include <stdint.h>
enum class GithubInstallResult { Done, Retry, Refused };

struct GithubUpdate {
    bool checked = false;    // a release was found at least once
    bool checking = false;   // check queued or in progress
    bool available = false;  // newer than this firmware, with its files for this board
    bool installing = false;
    uint8_t progress = 0;    // percent, while installing
    uint32_t checkRequest = 0;
    uint32_t installRequest = 0;  // acknowledges an accepted dashboard command
    uint32_t retrySeconds = 0;
    char version[24] = "";   // of the latest release
    char error[80] = "";     // last problem, "" when none
};

// Checks or installs when it is time. Called every few seconds by the market
// task, which makes the other HTTPS requests (no task and stack of its own:
// boards without PSRAM need that RAM for TLS).
void ghUpdatePoll();
GithubUpdate ghUpdateState();
bool ghUpdateCheck();  // queue an immediate check; false when disabled or busy

// Asks for the available update to be installed (within seconds, by the
// next ghUpdatePoll()); false when there is none.
bool ghUpdateInstall();

// Explicit, opt-in transition from the C++ firmware to a signed Rust release.
// The Rust image must carry both the C++ board marker and its Rust marker.
GithubUpdate ghRustMigrationState();
bool ghRustMigrationCheck();
bool ghRustMigrationInstall();

// A version that must not be installed automatically again (rolled back after
// a failed trial, see trial.h); `why` is shown while it is the latest release.
void ghUpdateRefuse(const char *version, const char *why);
