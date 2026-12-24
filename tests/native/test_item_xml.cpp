#include "test.hpp"

#include <string>
#include <vector>

#include "catalog/item_xml.hpp"

using kt::items::XmlElement;

namespace {
std::vector<XmlElement> all(const std::string& text) {
    std::vector<XmlElement> out;
    kt::items::xml_for_each_element(text, [&](const XmlElement& e) { out.push_back(e); });
    return out;
}
}  // namespace

TEST(item_xml_reads_elements_with_attributes_in_order) {
    const auto els = all(R"(<?xml version="1.0"?><database><ItemClasses version="8">
        <Food HealthBenefit="50" Id="a-1" Name="apple" />
        <Armor Id = "b" Name="tunic"/></ItemClasses></database>)");
    CHECK_EQ(els.size(), static_cast<std::size_t>(3));  // ItemClasses, Food, Armor (database has no attributes)
    CHECK_EQ(els[1].tag, std::string("Food"));
    CHECK_EQ(els[1].attributes.size(), static_cast<std::size_t>(3));
    CHECK_EQ(els[1].attributes[0].name, std::string("HealthBenefit"));
    CHECK_EQ(els[1].attributes[2].value, std::string("apple"));
    CHECK_EQ(*els[2].attr("Id"), std::string("b"));
    CHECK(els[2].attr("Missing") == nullptr);
}

TEST(item_xml_unescapes_entities_and_utf8_numeric_refs) {
    CHECK_EQ(kt::items::xml_unescape("a &amp; b &lt;c&gt; &quot;q&quot; &apos;"), std::string("a & b <c> \"q\" '"));
    CHECK_EQ(kt::items::xml_unescape("&#65;&#x42;&#261;"), std::string("AB\xC4\x85"));  // 261 = U+0105 a-ogonek
    CHECK_EQ(kt::items::xml_unescape("&unknown; & alone &#xZZ;"), std::string("&unknown; & alone &#xZZ;"));
}

TEST(item_xml_survives_malformed_input) {
    // unterminated tag, attribute without quotes, unterminated quote, stray '<', comments and CDATA
    const auto els = all("<A x=\"1\"><B y=2 z=\"3\"/><!-- <C q=\"no\"/> --><D w=\"open /><E v=\"ok\"/> < <F");
    bool has_b = false, has_c = false;
    for (const auto& e : els) {
        if (e.tag == "B") {
            has_b = true;
            CHECK(e.attr("y") == nullptr);  // unquoted value is not an attribute
            CHECK_EQ(*e.attr("z"), std::string("3"));
        }
        if (e.tag == "C") has_c = true;
    }
    CHECK(has_b);
    CHECK(!has_c);  // inside a comment
    all("");
    all("<");
    all("<<<<>>>>");
    all(std::string(1000, '<'));
}

TEST(item_xml_reads_localization_rows) {
    const auto loc = kt::items::parse_localization_table(
        "<Table><Row><Cell>ui_nm_apple</Cell><Cell>Apple</Cell><Cell>Jab&#322;ko</Cell></Row>"
        "<Row><Cell>ui_nm_pear</Cell><Cell>Pear</Cell><Cell></Cell></Row>"
        "<Row><Cell>only_key</Cell></Row><Row></Row><Row><Cell>broken</Cell>");
    CHECK_EQ(loc.at("ui_nm_apple"), std::string("Jab\xC5\x82ko"));
    CHECK_EQ(loc.at("ui_nm_pear"), std::string("Pear"));  // empty translation falls back to the original
    CHECK_EQ(loc.at("only_key"), std::string(""));
    CHECK(loc.find("broken") == loc.end());
}

#include <chrono>

TEST(item_xml_pathological_inputs_stay_linear) {
    // review M1/M2: untrusted mod text must not trigger quadratic scans
    const auto t0 = std::chrono::steady_clock::now();
    const std::string amps(200000, '&');
    CHECK_EQ(kt::items::xml_unescape(amps).size(), amps.size());
    std::string tags;
    for (int i = 0; i < 50000; ++i) tags += "<A x='1 ";
    tags += "'";
    all(tags);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(ms < 1500.0);
}
