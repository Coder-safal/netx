#include "netx/checks.hpp"

#include <iomanip>
#include <ostream>
#include <sstream>

namespace netx {
namespace {
// Length of the valid UTF-8 sequence starting at index, or 0 if the bytes are not valid UTF-8.
std::size_t utf8_length(const std::string& value, std::size_t index) {
    const auto byte = [&](std::size_t offset) { return static_cast<unsigned char>(value[index + offset]); };
    const unsigned char lead = byte(0);
    std::size_t length = 0;
    unsigned char low = 0x80, high = 0xbf;
    if (lead >= 0xc2 && lead <= 0xdf) length = 2;
    else if (lead >= 0xe0 && lead <= 0xef) {
        length = 3;
        if (lead == 0xe0) low = 0xa0;
        if (lead == 0xed) high = 0x9f;
    } else if (lead >= 0xf0 && lead <= 0xf4) {
        length = 4;
        if (lead == 0xf0) low = 0x90;
        if (lead == 0xf4) high = 0x8f;
    } else return 0;
    if (index + length > value.size()) return 0;
    if (byte(1) < low || byte(1) > high) return 0;
    for (std::size_t offset = 2; offset < length; ++offset)
        if (byte(offset) < 0x80 || byte(offset) > 0xbf) return 0;
    return length;
}
std::string quote(const std::string& value) {
    std::ostringstream out;
    out << '"';
    for (std::size_t index = 0; index < value.size(); ++index) {
        const auto c = static_cast<unsigned char>(value[index]);
        switch (c) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (c < 32 || c == 127) {
                out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(c) << std::dec;
            } else if (c < 128) {
                out << static_cast<char>(c);
            } else if (const auto length = utf8_length(value, index)) {
                out.write(value.data() + index, static_cast<std::streamsize>(length));
                index += length - 1;
            } else {
                // JSON must be valid UTF-8; replace stray bytes with U+FFFD.
                out << "\\ufffd";
            }
        }
    }
    out << '"';
    return out.str();
}
// Text reports carry remote data (DNS records, certificate fields, helper output). Escape control characters
// and invalid UTF-8 so a hostile value cannot inject terminal escape sequences. Newlines inside multi-line
// values are kept and indented under their key.
std::string printable(const std::string& value, const std::string& continuation = "") {
    std::ostringstream out;
    for (std::size_t index = 0; index < value.size(); ++index) {
        const auto c = static_cast<unsigned char>(value[index]);
        if (c == '\n') {
            if (index + 1 < value.size()) {
                out << '\n';
                if (value[index + 1] != '\n') out << continuation;
            }
        } else if (c == '\t') {
            out << '\t';
        } else if (c < 32 || c == 127) {
            out << "\\x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(c) << std::dec;
        } else if (c < 128) {
            out << static_cast<char>(c);
        } else if (const auto length = utf8_length(value, index)) {
            // U+0080..U+009F (C1 controls, encoded C2 80..C2 9F) include CSI and are honoured by some terminals.
            if (length == 2 && c == 0xc2 && static_cast<unsigned char>(value[index + 1]) <= 0x9f)
                out << "\\u00" << std::hex << std::setw(2) << std::setfill('0')
                    << static_cast<int>(static_cast<unsigned char>(value[index + 1])) << std::dec;
            else out.write(value.data() + index, static_cast<std::streamsize>(length));
            index += length - 1;
        } else {
            out << "\xef\xbf\xbd";
        }
    }
    return out.str();
}
}

bool NaturalLess::operator()(const std::string& left, const std::string& right) const {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    std::size_t i = 0, j = 0;
    while (i < left.size() && j < right.size()) {
        if (digit(left[i]) && digit(right[j])) {
            auto start_i = i, start_j = j;
            while (start_i < left.size() && left[start_i] == '0') ++start_i;
            while (start_j < right.size() && right[start_j] == '0') ++start_j;
            auto end_i = start_i, end_j = start_j;
            while (end_i < left.size() && digit(left[end_i])) ++end_i;
            while (end_j < right.size() && digit(right[end_j])) ++end_j;
            if (end_i - start_i != end_j - start_j) return end_i - start_i < end_j - start_j;
            const int order = left.compare(start_i, end_i - start_i, right, start_j, end_j - start_j);
            if (order != 0) return order < 0;
            i = end_i;
            j = end_j;
        } else {
            if (left[i] != right[j]) return static_cast<unsigned char>(left[i]) < static_cast<unsigned char>(right[j]);
            ++i;
            ++j;
        }
    }
    if (i < left.size() || j < right.size()) return j < right.size() && i == left.size();
    // Equal apart from leading zeros: fall back to plain ordering so distinct keys never collide.
    return left < right;
}
std::string status_name(Status status) {
    switch (status) {
    case Status::pass: return "PASS";
    case Status::warn: return "WARN";
    case Status::fail: return "FAIL";
    case Status::skipped: return "SKIPPED";
    }
    return "FAIL";
}
int result_exit(const std::vector<Result>& results) {
    bool warning = false;
    for (const auto& result : results) {
        if (result.status == Status::fail) return 1;
        warning |= result.status == Status::warn || (result.status == Status::skipped && !result.not_applicable);
    }
    return warning ? 3 : 0;
}
std::string printable_text(const std::string& value) { return printable(value, "  "); }
void render_results(const std::vector<Result>& results, bool json, std::ostream& output) {
    if (json) output << "{\"schema_version\":1,\"exit_code\":" << result_exit(results) << ",\"results\":[";
    bool first = true;
    for (const auto& result : results) {
        if (json) {
            if (!first) output << ',';
            first = false;
            output << "{\"check\":" << quote(result.check) << ",\"status\":" << quote(status_name(result.status))
                   << ",\"summary\":" << quote(result.summary) << ",\"elapsed_ms\":";
            std::ostringstream elapsed;
            elapsed << std::fixed << std::setprecision(3) << result.elapsed_ms;
            output << elapsed.str() << ",\"details\":{";
            bool detail_first = true;
            for (const auto& item : result.details) {
                if (!detail_first) output << ',';
                detail_first = false;
                output << quote(item.first) << ':' << quote(item.second);
            }
            output << "},\"hints\":[";
            for (std::size_t i = 0; i < result.hints.size(); ++i) {
                if (i) output << ',';
                output << quote(result.hints[i]);
            }
            output << "]}";
        } else {
            output << status_name(result.status) << ' ' << printable(result.check) << ": " << printable(result.summary, "  ") << '\n';
            for (const auto& item : result.details)
                output << "  " << printable(item.first) << ": " << printable(item.second, "    ") << '\n';
            std::ostringstream elapsed;
            elapsed << std::fixed << std::setprecision(2) << result.elapsed_ms;
            output << (result.check == "DNS" ? "  Lookup time: " : "  Elapsed time: ") << elapsed.str() << " ms\n";
            for (const auto& hint : result.hints) output << "  Hint: " << printable(hint, "    ") << '\n';
        }
    }
    if (json) output << "]}\n";
}
}
