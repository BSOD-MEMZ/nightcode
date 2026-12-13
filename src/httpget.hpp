// NightCode - one blocking HTTPS GET.
//
// The extension market needs exactly this and nothing else: fetch `index.json`
// and, per extension, the handful of files it contributes. Streaming, headers and
// retries stay in ai.cpp; this is deliberately the smallest thing that can read a
// raw.githubusercontent.com URL, follow its redirects and report why it failed.
#pragma once

#include <string>

namespace nc {

struct HttpGetResult {
    bool ok = false;
    int status = 0;
    std::string body;
    std::string error;     // human readable, always set when !ok
    std::string finalUrl;  // after redirects
};

// `maxBytes` bounds the body so a wrong URL cannot balloon the working set.
HttpGetResult httpGet(const std::string &url, int timeoutMs = 15000,
                      size_t maxBytes = 4 * 1024 * 1024);

}  // namespace nc
