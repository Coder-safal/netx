#pragma once

#include <map>
#include <iosfwd>
#include <string>
#include <vector>
#include <utility>

namespace netx {
enum class Status { pass, warn, fail, skipped };
// Orders keys so embedded numbers compare by value: record_2 sorts before record_10.
struct NaturalLess {
    bool operator()(const std::string& left, const std::string& right) const;
};
struct Result {
    explicit Result(std::string name) : check(std::move(name)) {}
    std::string check;
    Status status = Status::pass;
    std::string summary;
    std::map<std::string, std::string, NaturalLess> details;
    std::vector<std::string> hints;
    double elapsed_ms = 0;
    // A SKIPPED check that cannot apply to this target (TLS for plain HTTP) does not affect the exit code.
    bool not_applicable = false;
};
struct Options {
    int timeout = 5;
    int redirects = 10;
    long body_limit = 1048576;
    int count = 4;
    int max_hops = 16;
    int port_filter = 0;
    int family = 0;
    bool established = false;
    bool chain = false;
    bool json = false;
    std::string ca_file;
    std::string ports;
};
struct Target {
    std::string url;
    std::string host;
    int port = 0;
    bool secure = false;
};
Target parse_target(const std::string& input, const std::string& default_scheme = "https");
Result http_check(const Target& target, const Options& options);
Result tls_check(const Target& target, const Options& options);
std::vector<Result> tcp_checks(const Target& target, const Options& options);
Result ports_check(const Options& options);
Result ping_check(const Target& target, const Options& options);
Result trace_check(const Target& target, const Options& options);
std::string status_name(Status status);
int result_exit(const std::vector<Result>& results);
void render_results(const std::vector<Result>& results, bool json, std::ostream& output);
// Escape control characters and invalid UTF-8 for terminal text output.
std::string printable_text(const std::string& value);
}
