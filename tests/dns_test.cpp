#include "netx/dns.hpp"

#include <arpa/nameser.h>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
std::vector<unsigned char> response(int type) {
    // A single question for example.test and an answer using DNS name compression.
    std::vector<unsigned char> packet = {
        0x12, 0x34, 0x81, 0x80, 0, 1, 0, 1, 0, 0, 0, 0,
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 4, 't', 'e', 's', 't', 0,
        0, static_cast<unsigned char>(type), 0, 1,
        0xc0, 0x0c, 0, static_cast<unsigned char>(type), 0, 1,
        0, 0, 0, 60, 0, static_cast<unsigned char>(type == ns_t_a ? 4 : 16)
    };
    if (type == ns_t_a) packet.insert(packet.end(), {192, 0, 2, 1});
    else packet.insert(packet.end(), {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1});
    return packet;
}
// A response for example.test with arbitrary answers: each answer is (type, rdata) with a compressed owner name.
std::vector<unsigned char> answers(const std::vector<std::pair<int, std::vector<unsigned char>>>& records, int rcode = 0) {
    std::vector<unsigned char> packet = {
        0x12, 0x34, 0x81, static_cast<unsigned char>(0x80 | rcode), 0, 1, 0, static_cast<unsigned char>(records.size()), 0, 0, 0, 0,
        7, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 4, 't', 'e', 's', 't', 0, 0, 1, 0, 1};
    for (const auto& record : records) {
        const auto type = static_cast<unsigned>(record.first);
        const auto length = record.second.size();
        packet.insert(packet.end(), {0xc0, 0x0c, static_cast<unsigned char>(type >> 8), static_cast<unsigned char>(type & 0xff),
                                     0, 1, 0, 0, 0x0e, 0x10, static_cast<unsigned char>(length >> 8),
                                     static_cast<unsigned char>(length & 0xff)});
        packet.insert(packet.end(), record.second.begin(), record.second.end());
    }
    return packet;
}
netx::DnsResult parse(const std::vector<unsigned char>& packet, int type = ns_t_a) {
    return netx::parse_dns_response(packet.data(), static_cast<int>(packet.size()), type);
}
}

int main() {
    auto packet = response(ns_t_a);
    auto result = parse(packet);
    expect(result.error.empty(), "valid A response succeeds");
    expect(result.records.size() == 1, "one A record");
    if (!result.records.empty()) {
        expect(result.records[0].address == "192.0.2.1", "A address decoded");
        expect(result.records[0].ttl == 60, "TTL decoded");
    }
    result = parse(response(ns_t_aaaa), ns_t_aaaa);
    expect(result.error.empty() && result.records.size() == 1, "valid AAAA response succeeds");
    if (!result.records.empty()) expect(result.records[0].address == "2001:db8::1", "IPv6 decoded");
    expect(!parse({}).error.empty(), "empty packet rejected");
    packet.pop_back();
    expect(!parse(packet).error.empty(), "truncated record rejected");
    packet = response(ns_t_a);
    packet[3] = 0x83;
    expect(parse(packet).error.find("NXDOMAIN") != std::string::npos, "NXDOMAIN classified");
    packet[3] = 0x82;
    expect(parse(packet).error.find("SERVFAIL") != std::string::npos, "SERVFAIL classified");
    packet = response(ns_t_a);
    packet[2] |= 0x02;
    expect(!parse(packet).error.empty(), "truncated flag rejected");
    packet = response(ns_t_a);
    expect(!parse(packet, ns_t_aaaa).error.empty(), "missing requested record type reported");
    packet[packet.size() - 5] = 3;
    expect(!parse(packet).error.empty(), "invalid address length rejected");

    // Machine-readable failure classes keep resolver failures apart from missing records.
    packet = response(ns_t_a);
    packet[3] = 0x83;
    expect(parse(packet).error_type == "nxdomain", "NXDOMAIN error_type");
    packet[3] = 0x82;
    expect(parse(packet).error_type == "servfail", "SERVFAIL error_type");
    packet[3] = 0x85;
    expect(parse(packet).error.find("REFUSED") != std::string::npos && parse(packet).error_type == "refused",
           "REFUSED is named and classified");
    packet[3] = 0x84;
    expect(parse(packet).error_type == "server_error", "other rcodes are server_error");
    expect(parse(response(ns_t_a), ns_t_aaaa).error_type == "no_records", "missing type is no_records");
    expect(parse({}).error_type == "malformed", "empty packet is malformed");
    packet = response(ns_t_a);
    packet[2] |= 0x02;
    expect(parse(packet).error_type == "truncated", "TC flag is truncated");
    expect(parse(response(ns_t_a)).error_type.empty(), "success has no error_type");

    // Answers of another type (a CNAME before the A record) are skipped, not rejected.
    const std::vector<unsigned char> alias = {5, 'a', 'l', 'i', 'a', 's', 0xc0, 0x0c};
    auto mixed = parse(answers({{ns_t_cname, alias}, {ns_t_a, {192, 0, 2, 7}}}));
    expect(mixed.error.empty() && mixed.records.size() == 1 && mixed.records[0].address == "192.0.2.7",
           "CNAME chain then A");
    expect(mixed.records.size() == 1 && mixed.records[0].ttl == 3600, "TTL from answer");
    auto cname = parse(answers({{ns_t_cname, alias}}), ns_t_cname);
    expect(cname.records.size() == 1 && cname.records[0].address == "alias.example.test", "compressed CNAME expanded");
    auto ptr = parse(answers({{ns_t_ptr, {4, 'h', 'o', 's', 't', 0}}}), ns_t_ptr);
    expect(ptr.records.size() == 1 && ptr.records[0].address == "host", "PTR decoded");
    auto mx = parse(answers({{ns_t_mx, {0, 10, 4, 'm', 'a', 'i', 'l', 0xc0, 0x0c}}}), ns_t_mx);
    expect(mx.records.size() == 1 && mx.records[0].address == "10 mail.example.test", "MX decoded");
    expect(parse(answers({{ns_t_mx, {0, 10}}}), ns_t_mx).error_type == "malformed", "MX without exchange rejected");
    expect(parse(answers({{ns_t_mx, {0}}}), ns_t_mx).error_type == "malformed", "short MX rejected");
    auto txt = parse(answers({{ns_t_txt, {2, 'h', 'i', 0, 1, '"'}}}), ns_t_txt);
    expect(txt.records.size() == 1 && txt.records[0].address == "\"hi\" \"\" \"\"\"", "TXT strings kept verbatim");
    expect(parse(answers({{ns_t_txt, {5, 'h', 'i'}}}), ns_t_txt).error_type == "malformed", "TXT overrun rejected");
    auto caa = parse(answers({{257, {0, 5, 'i', 's', 's', 'u', 'e', 'c', 'a'}}}), 257);
    expect(caa.records.size() == 1 && caa.records[0].address == "0 issue \"ca\"", "CAA decoded");
    expect(parse(answers({{257, {0, 9, 'i'}}}), 257).error_type == "malformed", "CAA tag overrun rejected");
    expect(parse(answers({{257, {0}}}), 257).error_type == "malformed", "short CAA rejected");
    std::vector<unsigned char> soa = {1, 'a', 0, 1, 'b', 0};
    for (int i = 0; i < 20; ++i) soa.push_back(static_cast<unsigned char>(i == 3 ? 7 : 0));
    auto soa_result = parse(answers({{ns_t_soa, soa}}), ns_t_soa);
    expect(soa_result.records.size() == 1 && soa_result.records[0].address == "a b 7 0 0 0 0", "SOA decoded");
    soa.pop_back();
    expect(parse(answers({{ns_t_soa, soa}}), ns_t_soa).error_type == "malformed", "short SOA rejected");
    expect(parse(answers({{ns_t_ns, {1, 'n', 0, 0}}}), ns_t_ns).error_type == "malformed", "trailing NS data rejected");
    expect(parse(answers({{ns_t_ns, {0xc0, 0xff}}}), ns_t_ns).error_type == "malformed", "bad compression pointer rejected");
    expect(parse(answers({{ns_t_ns, {}}}), ns_t_ns).error_type == "malformed", "empty NS rejected");
    for (int size = 0; size < static_cast<int>(packet.size()); ++size)
        parse(std::vector<unsigned char>(packet.begin(), packet.begin() + size));  // must not crash on any prefix
    expect(netx::dns_type("CAA") == 257 && netx::dns_type("a") == 0 && netx::dns_type("ANY") == 0,
           "supported types are exact and upper-case");
    return failures == 0 ? 0 : 1;
}
