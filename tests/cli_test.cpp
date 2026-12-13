#include "netx/checks.hpp"
#include "netx/cli.hpp"
#include "netx/version.hpp"
#include "netx/dns.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void check_help(const std::vector<std::string_view>& arguments) {
    std::ostringstream output, errors;
    expect(netx::run_cli(arguments, output, errors) == 0, "help succeeds");
    expect(output.str().find("Usage: netx") != std::string::npos, "help includes usage");
    expect(errors.str().empty(), "help does not write errors");
}

void check_invalid(const std::vector<std::string_view>& arguments) {
    std::ostringstream output, errors;
    expect(netx::run_cli(arguments, output, errors) == 2, "invalid input returns 2");
    expect(output.str().empty(), "invalid input does not write stdout");
    expect(errors.str().find("--help") != std::string::npos, "error points to help");
}
}

int main() {
    check_help({});
    check_help({"--help"});
    check_help({"-h"});
    check_help({"dns", "--help"});
    for (const auto option : {"--version", "-V"}) {
        std::ostringstream output, errors;
        expect(netx::run_cli({option}, output, errors) == 0, "version succeeds");
        expect(output.str() == "netx " + std::string(netx::version) + "\n",
               "version output matches the configured project version");
        expect(errors.str().empty(), "version does not write errors");
    }
    check_invalid({"--unknown"});
    check_invalid({"dns"});
    check_invalid({"--version", "extra"});
    check_invalid({"--help", "--unknown"});
    check_invalid({"--version", "--help"});
    check_invalid({"dns", "https://safal.me"});
    check_invalid({"dns", "bad..host"});
    check_invalid({"dns", "-bad.host"});
    check_invalid({"dns", "safal.me", "--type", "INVALID"});
    check_invalid({"dns", "safal.me", "--server", "not-an-ip"});
    check_invalid({"dns", "safal.me", "--timeout", "0"});
    check_invalid({"dns", "safal.me", "--timeout", "2s"});
    check_invalid({"dns", "safal.me", "--timeout", "31"});
    check_invalid({"dns", "safal.me", "--type"});
    check_invalid({"dns", "safal.me", "--type", "A", "--type", "A"});
    {
        std::ostringstream output, errors;
        bool called = false;
        const auto resolver = [&](const netx::DnsOptions& options) {
            called = true;
            expect(options.host == "safal.me", "DNS receives hostname");
            expect(options.type == "A", "DNS defaults to A");
            expect(options.server.empty(), "DNS defaults to system resolver");
            expect(options.timeout_seconds == 2, "DNS default timeout");
            return netx::DnsResult{{{"76.76.21.21", 60}}, "", 1.25, ""};
        };
        expect(netx::run_cli({"dns", "safal.me"}, output, errors, resolver) == 0,
               "DNS command succeeds");
        expect(called, "DNS command invokes resolver");
        expect(output.str().find("76.76.21.21  TTL 60s") != std::string::npos,
               "DNS prints address and TTL");
        expect(output.str().find("1.25 ms") != std::string::npos, "DNS prints timing");
        expect(errors.str().empty(), "successful DNS has no errors");
    }
    {
        std::ostringstream output, errors;
        const auto resolver = [&](const netx::DnsOptions& options) {
            expect(options.type == "AAAA", "DNS receives requested type");
            expect(options.server == "127.0.0.1", "DNS receives server");
            expect(options.timeout_seconds == 1, "DNS receives timeout");
            return netx::DnsResult{{}, "NXDOMAIN: domain does not exist", 1, "nxdomain"};
        };
        expect(netx::run_cli({"dns", "missing.test", "--type", "AAAA", "--server",
                             "127.0.0.1", "--timeout", "1"}, output, errors, resolver) == 1,
               "DNS lookup failure returns 1");
        expect(output.str().empty(), "failed DNS leaves stdout empty");
        expect(errors.str().find("NXDOMAIN") != std::string::npos, "DNS failure explains cause");
    }
    {
        std::ostringstream output, errors;
        const auto resolver = [&](const netx::DnsOptions& options) {
            expect(options.host == "_dmarc.safal.me", "DNS accepts underscore labels");
            return netx::DnsResult{{{"\"v=DMARC1\"", 60}}, "", 1, ""};
        };
        expect(netx::run_cli({"dns", "_dmarc.safal.me", "--type", "TXT"}, output, errors, resolver) == 0,
               "underscore TXT lookup succeeds");
        check_invalid({"dns", "bad_host.", "--type", "INVALID"});
    }
    {
        std::ostringstream output, errors;
        const auto resolver = [&](const netx::DnsOptions&) {
            netx::DnsResult result;
            for (int index = 1; index <= 12; ++index) result.records.push_back({"192.0.2." + std::to_string(index), 60});
            return result;
        };
        expect(netx::run_cli({"dns", "safal.me", "--json"}, output, errors, resolver) == 0, "multi-record DNS succeeds");
        const auto text = output.str();
        const auto second = text.find("\"record_2\"");
        const auto tenth = text.find("\"record_10\"");
        expect(second != std::string::npos && tenth != std::string::npos && second < tenth,
               "record_2 is rendered before record_10");
    }
    {
        std::ostringstream output, errors;
        const auto resolver = [&](const netx::DnsOptions&) {
            return netx::DnsResult{{{"caf\xc3\xa9 \xf0\x9f\x8c\x90 bad\xff", 60}}, "", 1, ""};
        };
        expect(netx::run_cli({"dns", "safal.me", "--type", "TXT", "--json"}, output, errors, resolver) == 0,
               "UTF-8 TXT lookup succeeds");
        expect(output.str().find("caf\xc3\xa9 \xf0\x9f\x8c\x90 bad\\ufffd") != std::string::npos,
               "JSON keeps valid UTF-8 and replaces invalid bytes");
    }
    {
        std::ostringstream output, errors;
        const auto resolver = [&](const netx::DnsOptions& options) {
            return netx::DnsResult{{}, options.type == "A" ? "A-failure" : "AAAA-failure", 1, "internal"};
        };
        expect(netx::run_cli({"diagnose", "missing.invalid", "--json"}, output, errors, resolver) == 1,
               "diagnose fails when DNS fails");
        expect(output.str().find("A-failure") != std::string::npos && output.str().find("AAAA-failure") != std::string::npos,
               "diagnose reports both the A and AAAA failures");
    }
    {
        netx::NaturalLess less;
        expect(less("record_2", "record_10") && !less("record_10", "record_2"), "natural order compares numbers");
        expect(less("chain_1_Cert", "chain_1_Issuer") && less("a", "b") && less("a", "a1"), "natural order for text");
        expect(!less("key", "key") && (less("1", "01") != less("01", "1")), "natural order is strict");
    }
    {
        netx::Result skipped{"TLS"};
        skipped.status = netx::Status::skipped;
        expect(netx::result_exit({skipped}) == 3, "a skipped check warns");
        skipped.not_applicable = true;
        expect(netx::result_exit({skipped}) == 0, "a not-applicable check does not warn");
        netx::Result http{"HTTP"};
        std::ostringstream text;
        netx::render_results({http}, false, text);
        expect(text.str().find("Elapsed time:") != std::string::npos && text.str().find("Lookup time") == std::string::npos,
               "non-DNS checks are not labelled as a lookup");
    }
    // --help is honoured after targets and options, for every command.
    for (const auto command : {"dns", "http", "tls", "diagnose", "check", "tcp", "ping", "trace"}) {
        check_help({command, "safal.me", "--help"});
        check_help({command, "--json", "-h", "--unknown-after-help"});
    }
    check_help({"ports", "--json", "--help"});
    check_invalid({"dns", "--unknown", "--help"});

    // Malformed input is rejected with exit 2 and never reaches a check.
    const std::string long_name(10000, 'a');
    const std::string long_label = std::string(64, 'a') + ".test";
    std::string long_host;
    while (long_host.size() < 254) long_host += "abcdefghi.";
    long_host += "test";
    std::vector<std::string> list33;
    for (int i = 1; i <= 33; ++i) list33.push_back(std::to_string(i));
    std::string ports33, resolvers33;
    for (const auto& item : list33) {
        ports33 += (ports33.empty() ? "" : ",") + item;
        resolvers33 += (resolvers33.empty() ? "" : ",") + std::string("192.0.2.") + item;
    }
    const std::vector<std::vector<std::string>> invalid = {
        {"bogus"}, {"dns", ""}, {"dns", "safal.me", "extra.example"}, {"ports", "safal.me"},
        {"http", "", "safal.me"}, {"dns", "safal.me", "--server", ""}, {"dns", "safal.me", "--timeout=5"},
        {"dns", "safal.me", "--timeout", "-1"}, {"dns", "safal.me", "--timeout", "+5"},
        {"dns", "safal.me", "--timeout", " 5"}, {"dns", "safal.me", "--timeout", "1.5"},
        {"dns", "safal.me", "--timeout", "0x5"}, {"dns", "safal.me", "--timeout", "99999999999999999999"},
        {"dns", long_name}, {"dns", long_label}, {"dns", long_host}, {"dns", "safal.me/path"},
        {"dns", "safal.me", "--server", "::1"}, {"dns", "safal.me", "--server", "192.0.2.1:0"},
        {"dns", "safal.me", "--server", "192.0.2.1:65536"}, {"dns", "safal.me", "--server", "192.0.2.1:"},
        {"dns", "safal.me", "--server", "192.0.2.256"}, {"dns", "safal.me", "--compare", "192.0.2.1,,192.0.2.2"},
        {"dns", "safal.me", "--compare", resolvers33}, {"dns", "safal.me", "--server", "192.0.2.1", "--compare", "192.0.2.2"},
        {"dns", "safal.me", "-4"}, {"dns", "safal.me", "--type", "a"},
        {"http", long_name}, {"http", "ftp://safal.me"}, {"http", "https://user:pass@safal.me/"},
        {"http", "https://safal.me:0/"}, {"http", "https://safal.me:65536/"}, {"http", "https://::1/"},
        {"http", "safal.me", "--max-redirects", "51"}, {"http", "safal.me", "--max-body", "0"},
        {"http", "safal.me", "--max-body", "104857601"}, {"http", "safal.me", "-4", "--ipv6"},
        {"http", "safal.me", "-4", "-4"}, {"http", "safal.me", "--ca-file", "/nonexistent/ca.pem"},
        {"http", "safal.me", "--ca-file", "/"}, {"http", "safal.me", "--chain"},
        {"tls", "http://safal.me"}, {"tls", "HTTP://safal.me"}, {"tls", "safal.me", "--max-body", "5"},
        {"diagnose", "127.0.0.1", "-6"}, {"check", "[::1]", "--ipv4"}, {"tcp", "127.0.0.1", "--ipv6"},
        {"tcp", "safal.me", "--ports", ports33}, {"tcp", "safal.me", "--ports", "22,,80"},
        {"tcp", "safal.me", "--ports", "-1"}, {"tcp", "safal.me", "--port", "80"},
        {"ports", "--timeout", "5"}, {"ports", "--port", "65536"}, {"ping", "safal.me", "--count", "21"},
        {"ping", "127.0.0.1", "-6"}, {"trace", "safal.me", "--max-hops", "65"}, {"trace", "[::1]", "-4"},
        {"trace", "safal.me", "--count", "2"}, {"--version", "--version"}, {"-V", "dns"},
    };
    for (const auto& arguments : invalid) {
        const std::vector<std::string_view> views(arguments.begin(), arguments.end());
        std::ostringstream output, errors;
        const auto code = netx::run_cli(views, output, errors, [&](const netx::DnsOptions&) {
            expect(false, "invalid input must not reach the resolver");
            return netx::DnsResult{};
        });
        std::string joined;
        for (const auto& argument : arguments) joined += argument.substr(0, 40) + ' ';
        expect(code == 2, "exit 2 for: " + joined);
        expect(output.str().empty(), "no stdout for: " + joined);
        expect(errors.str().find("--help") != std::string::npos, "help hint for: " + joined);
    }

    // DNS failures carry a machine-readable error_type next to the human summary.
    {
        std::ostringstream output, errors;
        const auto resolver = [](const netx::DnsOptions&) {
            netx::DnsResult result;
            result.error = "DNS timeout: resolver did not respond";
            result.error_type = "timeout";
            return result;
        };
        expect(netx::run_cli({"dns", "safal.me", "--json"}, output, errors, resolver) == 1, "DNS timeout fails");
        expect(output.str().find("\"error_type\":\"timeout\"") != std::string::npos, "error_type rendered");
        expect(errors.str().empty(), "JSON failure keeps stderr empty");
    }

    // Remote data cannot inject terminal control sequences into text reports; JSON escapes them.
    {
        const std::string hostile = "ok\x1b[2J\x1b]0;title\x07 \x7f \xc2\x9b" "31m caf\xc3\xa9 bad\xff";
        const auto resolver = [&](const netx::DnsOptions&) { return netx::DnsResult{{{hostile, 60}}, "", 1, ""}; };
        std::ostringstream text, errors;
        expect(netx::run_cli({"dns", "safal.me", "--type", "TXT"}, text, errors, resolver) == 0, "hostile TXT succeeds");
        const auto out = text.str();
        expect(out.find('\x1b') == std::string::npos && out.find('\x07') == std::string::npos &&
               out.find('\x7f') == std::string::npos && out.find("\xc2\x9b") == std::string::npos,
               "text output contains no raw control characters");
        expect(out.find("ok\\x1b[2J\\x1b]0;title\\x07 \\x7f \\u009b31m caf\xc3\xa9 bad\xef\xbf\xbd") != std::string::npos,
               "control characters are shown escaped and valid UTF-8 is kept");
        std::ostringstream json;
        netx::run_cli({"dns", "safal.me", "--type", "TXT", "--json"}, json, errors, resolver);
        expect(json.str().find("ok\\u001b[2J\\u001b]0;title\\u0007 \\u007f") != std::string::npos,
               "JSON escapes control characters");
        expect(netx::printable_text("line 1\nline 2\n") == "line 1\n  line 2", "multi-line values are indented");
        netx::Result result{"CHECK"};
        result.summary = "quote \" backslash \\ tab \t newline \n end";
        std::ostringstream rendered;
        netx::render_results({result}, true, rendered);
        expect(rendered.str().find("\"quote \\\" backslash \\\\ tab \\t newline \\n end\"") != std::string::npos,
               "JSON escapes quotes, backslashes, and whitespace");
        expect(rendered.str().find("\"details\":{},\"hints\":[]") != std::string::npos, "empty details and hints");
    }

    // Exit-code aggregation.
    {
        netx::Result pass{"A"}, warn{"B"}, fail{"C"};
        warn.status = netx::Status::warn;
        fail.status = netx::Status::fail;
        expect(netx::result_exit({}) == 0 && netx::result_exit({pass}) == 0, "pass exits 0");
        expect(netx::result_exit({pass, warn}) == 3, "warn exits 3");
        expect(netx::result_exit({warn, fail, pass}) == 1, "fail wins over warn");
        std::ostringstream rendered;
        netx::render_results({pass, warn}, true, rendered);
        expect(rendered.str().rfind("{\"schema_version\":1,\"exit_code\":3,", 0) == 0, "JSON exit_code matches");
    }
    return failures == 0 ? 0 : 1;
}
