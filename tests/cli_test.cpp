#include "netx/checks.hpp"
#include "netx/cli.hpp"
#include "netx/version.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
int failures = 0;

void expect(bool condition, std::string_view message) {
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
            return netx::DnsResult{{{"76.76.21.21", 60}}, "", 1.25};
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
            return netx::DnsResult{{}, "NXDOMAIN: domain does not exist", 1};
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
            return netx::DnsResult{{{"\"v=DMARC1\"", 60}}, "", 1};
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
            return netx::DnsResult{{{"caf\xc3\xa9 \xf0\x9f\x8c\x90 bad\xff", 60}}, "", 1};
        };
        expect(netx::run_cli({"dns", "safal.me", "--type", "TXT", "--json"}, output, errors, resolver) == 0,
               "UTF-8 TXT lookup succeeds");
        expect(output.str().find("caf\xc3\xa9 \xf0\x9f\x8c\x90 bad\\ufffd") != std::string::npos,
               "JSON keeps valid UTF-8 and replaces invalid bytes");
    }
    {
        std::ostringstream output, errors;
        const auto resolver = [&](const netx::DnsOptions& options) {
            return netx::DnsResult{{}, options.type == "A" ? "A-failure" : "AAAA-failure", 1};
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
    return failures == 0 ? 0 : 1;
}
