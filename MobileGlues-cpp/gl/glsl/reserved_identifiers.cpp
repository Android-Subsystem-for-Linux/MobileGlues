// MobileGlues - gl/glsl/reserved_identifiers.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v2.1:
//   https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt
// SPDX-License-Identifier: LGPL-2.1-only
// End of Source File Header
#include "reserved_identifiers.h"

#include <cctype>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

constexpr std::string_view kFixupPrefix = "_RESERVED_IDENTIFIER_FIXUP";

bool is_ident_start(char c) {
    unsigned char uc = static_cast<unsigned char>(c);
    return std::isalpha(uc) || uc == '_';
}

bool is_ident_char(char c) {
    unsigned char uc = static_cast<unsigned char>(c);
    return std::isalnum(uc) || uc == '_';
}

// Matches the non-prefix patterns SPIRV-Cross rewrites via
// `make_unreserved_identifier` that are valid ESSL identifiers:
//   - `_[0-9]+`
//   - `_[0-9]+_.*` (without consecutive underscores, which ESSL reserves)
//   - `_m[0-9]+`
bool is_restorable_spvc_reserved_name(std::string_view orig) {
    if (orig.size() < 2 || orig[0] != '_') {
        return false;
    }
    if (orig.find("__") != std::string_view::npos) {
        return false;
    }

    if (std::isdigit(static_cast<unsigned char>(orig[1]))) {
        size_t i = 2;
        while (i < orig.size() && std::isdigit(static_cast<unsigned char>(orig[i]))) {
            ++i;
        }
        return i == orig.size() || orig[i] == '_';
    }

    if (orig.size() >= 3 && orig[1] == 'm' && std::isdigit(static_cast<unsigned char>(orig[2]))) {
        size_t i = 3;
        while (i < orig.size() && std::isdigit(static_cast<unsigned char>(orig[i]))) {
            ++i;
        }
        return i == orig.size();
    }

    return false;
}

// Advances past a `//` line comment or `/* ... */` block comment starting at `pos`.
// Returns the new index (unchanged if `pos` is not at a comment).
size_t skip_comment(const std::string& src, size_t pos) {
    const size_t n = src.size();
    if (pos + 1 >= n || src[pos] != '/') {
        return pos;
    }
    if (src[pos + 1] == '/') {
        pos += 2;
        while (pos < n && src[pos] != '\n') {
            ++pos;
        }
        return pos;
    }
    if (src[pos + 1] == '*') {
        pos += 2;
        while (pos + 1 < n && !(src[pos] == '*' && src[pos + 1] == '/')) {
            ++pos;
        }
        return (pos + 1 < n) ? pos + 2 : n;
    }
    return pos;
}

// Advances past a preprocessor directive line starting at `#`, including `\` line
// continuations.
size_t skip_preprocessor_line(const std::string& src, size_t pos) {
    const size_t n = src.size();
    while (pos < n) {
        if (src[pos] == '\\' && pos + 1 < n) {
            if (src[pos + 1] == '\n') {
                pos += 2;
                continue;
            }
            if (src[pos + 1] == '\r' && pos + 2 < n && src[pos + 2] == '\n') {
                pos += 3;
                continue;
            }
        }
        if (src[pos] == '\n') {
            break;
        }
        ++pos;
    }
    return pos;
}

std::unordered_set<std::string> collect_identifiers(const std::string& src, bool skip_preprocessor) {
    std::unordered_set<std::string> idents;
    const size_t n = src.size();
    bool at_line_start = true;
    size_t i = 0;

    while (i < n) {
        const size_t after_comment = skip_comment(src, i);
        if (after_comment != i) {
            for (size_t k = i; k < after_comment; ++k) {
                if (src[k] == '\n') at_line_start = true;
            }
            i = after_comment;
            continue;
        }

        const char c = src[i];
        if (c == '\n') {
            at_line_start = true;
            ++i;
            continue;
        }
        if (skip_preprocessor && at_line_start && c == '#') {
            i = skip_preprocessor_line(src, i);
            at_line_start = false;
            continue;
        }
        if (c != ' ' && c != '\t' && c != '\r') {
            at_line_start = false;
        }

        if (is_ident_start(c)) {
            const size_t start = i;
            ++i;
            while (i < n && is_ident_char(src[i])) {
                ++i;
            }
            idents.emplace(src.data() + start, i - start);
        } else {
            ++i;
        }
    }
    return idents;
}

} // namespace

std::string restore_reserved_identifiers(const std::string& essl, const std::string& original_glsl) {
    if (essl.find(kFixupPrefix) == std::string::npos) {
        return essl;
    }

    std::unordered_set<std::string> essl_idents = collect_identifiers(essl, /*skip_preprocessor=*/true);
    std::vector<std::pair<std::string, std::string>> candidates;
    for (const std::string& ident : essl_idents) {
        if (ident.size() <= kFixupPrefix.size() || ident.compare(0, kFixupPrefix.size(), kFixupPrefix) != 0) {
            continue;
        }
        std::string_view orig(ident.data() + kFixupPrefix.size(), ident.size() - kFixupPrefix.size());
        if (is_restorable_spvc_reserved_name(orig)) {
            candidates.emplace_back(ident, std::string(orig));
        }
    }
    if (candidates.empty()) {
        return essl;
    }

    const std::unordered_set<std::string> orig_idents =
        collect_identifiers(original_glsl, /*skip_preprocessor=*/false);
    std::unordered_map<std::string, std::string> remap;
    for (const auto& [fixup_name, orig_name] : candidates) {
        if (orig_idents.find(orig_name) == orig_idents.end()) {
            continue;
        }
        if (orig_idents.find(fixup_name) != orig_idents.end()) {
            continue;
        }

        // If SPIRV-Cross also generated an internal temporary or unnamed member
        // using `orig_name`, move that internal symbol aside first so restoring
        // `fixup_name -> orig_name` cannot collide or shadow it.
        if (essl_idents.find(orig_name) != essl_idents.end() && remap.find(orig_name) == remap.end()) {
            std::string fresh = "_mg_spv" + orig_name;
            const char* sep = (!orig_name.empty() && orig_name.back() == '_') ? "" : "_";
            unsigned suffix = 1;
            while (essl_idents.find(fresh) != essl_idents.end() || orig_idents.find(fresh) != orig_idents.end()) {
                fresh = "_mg_spv" + orig_name + sep + std::to_string(suffix++);
            }
            essl_idents.insert(fresh);
            remap.emplace(orig_name, std::move(fresh));
        }
        remap.emplace(fixup_name, orig_name);
    }

    if (remap.empty()) {
        return essl;
    }

    std::string out;
    out.reserve(essl.size());
    const size_t n = essl.size();
    bool at_line_start = true;
    size_t i = 0;

    while (i < n) {
        const size_t after_comment = skip_comment(essl, i);
        if (after_comment != i) {
            out.append(essl, i, after_comment - i);
            for (size_t k = i; k < after_comment; ++k) {
                if (essl[k] == '\n') at_line_start = true;
            }
            i = after_comment;
            continue;
        }

        const char c = essl[i];
        if (c == '\n') {
            out.push_back(c);
            at_line_start = true;
            ++i;
            continue;
        }
        if (at_line_start && c == '#') {
            const size_t end = skip_preprocessor_line(essl, i);
            out.append(essl, i, end - i);
            i = end;
            at_line_start = false;
            continue;
        }
        if (c != ' ' && c != '\t' && c != '\r') {
            at_line_start = false;
        }

        if (is_ident_start(c)) {
            const size_t start = i;
            ++i;
            while (i < n && is_ident_char(essl[i])) {
                ++i;
            }
            std::string tok(essl.data() + start, i - start);
            auto it = remap.find(tok);
            if (it != remap.end()) {
                out.append(it->second);
            } else {
                out.append(tok);
            }
        } else {
            out.push_back(c);
            ++i;
        }
    }

    return out;
}
