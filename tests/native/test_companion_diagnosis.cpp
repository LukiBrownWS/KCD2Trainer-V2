// COMP-1: why the companion gave no answer, as plain contract logic (no sockets): each cause has its own code and
// its own description, the description says which host (and where it came from) and port was asked, and the
// polling rhythm of a silent companion grows up to a cap.
#include <set>
#include <string>

#include "contracts/companion_backoff.hpp"
#include "contracts/companion_diagnosis.hpp"
#include "test.hpp"

using namespace kt;

namespace {

CompanionTransport failed(int code, bool not_sent, const std::string& text = "") {
    static std::string keep;  // the view must outlive the call
    keep = text;
    return CompanionTransport{code, keep, not_sent};
}

const CompanionWhere kWhere{"203.0.113.7", CompanionHostSource::ServerAddress, 27880};

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

}  // namespace

TEST(companion_cause_classifies_winhttp_errors) {
    CHECK(classify_companion_transport(failed(12002, true)) == CompanionCause::Timeout);
    CHECK(classify_companion_transport(failed(12002, false)) == CompanionCause::NoReply);
    CHECK(classify_companion_transport(failed(12029, true)) == CompanionCause::Refused);
    CHECK(classify_companion_transport(failed(12007, true)) == CompanionCause::BadHost);
    CHECK(classify_companion_transport(failed(12005, true)) == CompanionCause::BadHost);
    CHECK(classify_companion_transport(failed(12030, false)) == CompanionCause::ConnectionLost);
    CHECK(classify_companion_transport(failed(12031, false)) == CompanionCause::ConnectionLost);
    CHECK(classify_companion_transport(failed(12152, false)) == CompanionCause::OtherService);
    CHECK(classify_companion_transport(failed(12175, false)) == CompanionCause::TransportError);  // anything else
    CHECK(classify_companion_transport(failed(0, true)) == CompanionCause::TransportError);        // no number at all
}

// Older fakes and logs only carry the number inside the text ("... failed (12002)").
TEST(companion_cause_falls_back_to_the_number_in_the_error_text) {
    CHECK(classify_companion_transport(failed(0, true, "WinHttpSendRequest failed (12002)")) == CompanionCause::Timeout);
    CHECK(classify_companion_transport(failed(0, false, "WinHttpReceiveResponse failed (12002)")) == CompanionCause::NoReply);
    CHECK(classify_companion_transport(failed(0, true, "WinHttpSendRequest failed (12029)")) == CompanionCause::Refused);
    CHECK(classify_companion_transport(failed(0, true, "WinHttpSendRequest failed (12007)")) == CompanionCause::BadHost);
    CHECK(classify_companion_transport(failed(0, false, "WinHttpReceiveResponse failed (12030)")) == CompanionCause::ConnectionLost);
    CHECK(classify_companion_transport(failed(0, true, "timed out")) == CompanionCause::TransportError);
    // the number the client recorded wins over whatever the text says
    CHECK(classify_companion_transport(failed(12029, true, "failed (12002)")) == CompanionCause::Refused);
}

TEST(companion_cause_codes_are_stable_and_distinct) {
    const CompanionCause all[] = {CompanionCause::Timeout,        CompanionCause::NoReply,       CompanionCause::Refused,
                                  CompanionCause::BadHost,        CompanionCause::ConnectionLost, CompanionCause::OtherService,
                                  CompanionCause::NoGrantModule,  CompanionCause::TransportError};
    std::set<std::string> codes, texts;
    for (CompanionCause c : all) {
        const std::string code = companion_cause_code(c);
        CHECK(!code.empty());
        codes.insert(code);
        texts.insert(companion_cause_text(c, kWhere, ""));
    }
    CHECK_EQ(codes.size(), std::size_t(8));  // one code per cause
    CHECK_EQ(texts.size(), std::size_t(8));  // and one description per cause
    CHECK_EQ(std::string(companion_cause_code(CompanionCause::Timeout)), std::string("timeout"));
    CHECK_EQ(std::string(companion_cause_code(CompanionCause::Refused)), std::string("refused"));
    CHECK_EQ(std::string(companion_cause_code(CompanionCause::BadHost)), std::string("bad_host"));
    CHECK_EQ(std::string(companion_cause_code(CompanionCause::ConnectionLost)), std::string("connection_lost"));
    CHECK_EQ(std::string(companion_cause_code(CompanionCause::OtherService)), std::string("other_service"));
    CHECK_EQ(std::string(companion_cause_code(CompanionCause::NoGrantModule)), std::string("no_grant_module"));
}

TEST(companion_cause_text_names_host_where_it_came_from_and_port) {
    for (CompanionCause c : {CompanionCause::Timeout, CompanionCause::NoReply, CompanionCause::Refused, CompanionCause::BadHost,
                             CompanionCause::ConnectionLost, CompanionCause::OtherService, CompanionCause::NoGrantModule,
                             CompanionCause::TransportError}) {
        const std::string server = companion_cause_text(c, {"203.0.113.7", CompanionHostSource::ServerAddress, 27880}, "");
        CHECK(has(server, "203.0.113.7"));
        CHECK(has(server, "27880"));
        CHECK(has(server, "-KcdMp_connect"));  // the host is the server's own address
        const std::string setting = companion_cause_text(c, {"companion.example", CompanionHostSource::Setting, 28111}, "");
        CHECK(has(setting, "companion.example"));
        CHECK(has(setting, "28111"));
        CHECK(has(setting, "ustawieni"));  // typed in the trainer's settings
        CHECK(!has(setting, "-KcdMp_connect"));
        const std::string arg = companion_cause_text(c, {"10.0.0.2", CompanionHostSource::Argument, 27880}, "");
        CHECK(has(arg, "argument"));
    }
}

TEST(companion_cause_text_never_asks_for_a_chat_command_or_leaks_a_link_code) {
    for (CompanionCause c : {CompanionCause::Timeout, CompanionCause::Refused, CompanionCause::NoGrantModule, CompanionCause::OtherService}) {
        const std::string t = companion_cause_text(c, kWhere, "detail");
        CHECK(!has(t, "/kt_link"));
        CHECK(!has(t, "X-KT-Link"));
    }
}

TEST(companion_cause_text_appends_the_technical_detail_last) {
    const std::string t = companion_cause_text(CompanionCause::Timeout, kWhere, "WinHttpSendRequest failed (12002)");
    const std::string tail = " (WinHttpSendRequest failed (12002))";
    CHECK(t.size() > tail.size() && t.compare(t.size() - tail.size(), tail.size(), tail) == 0);
    CHECK_EQ(companion_reason_core(t), companion_cause_text(CompanionCause::Timeout, kWhere, ""));
    // the same cause seen by another probe with another detail is the same reason
    CHECK_EQ(companion_reason_core(companion_cause_text(CompanionCause::Refused, kWhere, "a (1)")),
             companion_reason_core(companion_cause_text(CompanionCause::Refused, kWhere, "b (2)")));
    // different causes, or different hosts, are different reasons
    CHECK(companion_reason_core(companion_cause_text(CompanionCause::Refused, kWhere, "x (1)")) !=
          companion_reason_core(companion_cause_text(CompanionCause::Timeout, kWhere, "x (1)")));
    CHECK(companion_reason_core(companion_cause_text(CompanionCause::Refused, kWhere, "x (1)")) !=
          companion_reason_core(companion_cause_text(CompanionCause::Refused, {"198.51.100.1", CompanionHostSource::Setting, 27880}, "x (1)")));
}

TEST(companion_reason_core_leaves_other_reasons_alone) {
    CHECK_EQ(companion_reason_core("serwer odpowiedział HTTP 503 (Service Unavailable)"),
             std::string("serwer odpowiedział HTTP 503 (Service Unavailable)"));
    CHECK_EQ(companion_reason_core(""), std::string(""));
    CHECK_EQ(companion_reason_core("companion serwera nie odpowiada"), std::string("companion serwera nie odpowiada"));
}

TEST(companion_reply_shape_tells_the_companion_from_another_service) {
    CHECK(looks_like_companion_reply(R"({"v":1,"error":"not_found"})"));
    CHECK(looks_like_companion_reply(R"({"v":1,"linked":true,"inWorld":false})"));
    CHECK(looks_like_companion_reply(R"({"v":2,"error":"x"})"));  // a newer companion is still the companion
    CHECK(!looks_like_companion_reply("<html><body>Not Found</body></html>"));
    CHECK(!looks_like_companion_reply(""));
    CHECK(!looks_like_companion_reply("[1,2,3]"));
    CHECK(!looks_like_companion_reply(R"({"name":"srv","players":2})"));  // KCD:MP's own status JSON has no "v"
    CHECK(!looks_like_companion_reply(R"({"v":"1"})"));
}

TEST(companion_silence_delay_grows_to_a_cap_and_restarts) {
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 1), 5.0);
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 2), 10.0);
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 3), 20.0);
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 4), 40.0);
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 5), 60.0);
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 6), 60.0);
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 1000000), 60.0);  // no overflow
    CHECK_EQ(companion_silence_delay(5.0, 60.0, 0), 5.0);         // a count below 1 is the first
    CHECK_EQ(companion_silence_delay(5.0, 2.0, 3), 5.0);          // a cap below the base never shortens the base
}
