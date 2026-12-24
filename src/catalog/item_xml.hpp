// Readers for the two XML shapes the item data comes in: the game's table files (one element per
// record, every value an attribute) and the localization tables (<Row><Cell>key</Cell>...). Not a
// general XML parser. Never throws; malformed input is skipped, not fatal. Behaviour follows
// KCD2Trainer-SP (V1)'s item_tables_xml.* (which reads the same files), extended to keep attribute
// order, to skip comments/CDATA and to decode numeric references beyond ASCII as UTF-8.
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kt::items {

struct XmlAttribute {
    std::string name;
    std::string value;  // unescaped
};

struct XmlElement {
    std::string tag;
    std::vector<XmlAttribute> attributes;  // document order
    const std::string* attr(std::string_view name) const;
};

std::string xml_unescape(std::string_view s);
std::string xml_escape_attribute(std::string_view s);

// fn is called for every start or empty-element tag that has at least one well-formed attribute
// (name="value"). Comments, <? ?>, <! > and CDATA sections are skipped.
void xml_for_each_element(std::string_view text, const std::function<void(const XmlElement&)>& fn);

using LocalizationTable = std::unordered_map<std::string, std::string>;
// <Row><Cell>key</Cell><Cell>original</Cell><Cell>translated</Cell></Row>: translated when
// non-empty, else original. Rows without a complete first cell are skipped.
LocalizationTable parse_localization_table(std::string_view text);

}  // namespace kt::items
