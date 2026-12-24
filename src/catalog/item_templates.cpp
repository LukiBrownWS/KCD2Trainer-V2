#include "catalog/item_templates.hpp"

#include <cstdio>

namespace kt::items {
namespace {

void json_string(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

void json_opt(std::string& out, const std::string& s) {
    if (s.empty()) out += "null";
    else json_string(out, s);
}

void json_record(std::string& out, const ItemRecord& r, const std::string& indent) {
    const std::string in = indent + "  ";
    out += "{\n" + in + "\"id\": ";
    json_string(out, r.id);
    out += ",\n" + in + "\"name\": ";
    json_opt(out, r.internal_name);
    out += ",\n" + in + "\"kind\": ";
    json_string(out, r.kind);
    out += ",\n" + in + "\"category\": ";
    json_string(out, to_string(r.category));
    out += ",\n" + in + "\"type\": ";
    json_opt(out, r.type_label);
    out += ",\n" + in + "\"name_en\": ";
    json_opt(out, r.name_en);
    out += ",\n" + in + "\"name_pl\": ";
    json_opt(out, r.name_pl);
    out += ",\n" + in + "\"source\": ";
    json_string(out, r.source_path);
    out += ",\n" + in + "\"origin\": ";
    json_string(out, r.origin);
    out += ",\n" + in + "\"overrides\": [";
    for (std::size_t i = 0; i < r.overrides.size(); ++i) {
        if (i) out += ", ";
        json_string(out, r.overrides[i]);
    }
    out += "],\n" + in + "\"attributes\": {";
    for (std::size_t i = 0; i < r.attributes.size(); ++i) {
        out += i ? ",\n" : "\n";
        out += in + "  ";
        json_string(out, r.attributes[i].name);
        out += ": ";
        json_string(out, r.attributes[i].value);
    }
    out += r.attributes.empty() ? "}" : "\n" + in + "}";
    out += "\n" + indent + "}";
}

}  // namespace

std::string item_definition_xml(const ItemRecord& r) {
    std::string out = "<" + r.kind;
    for (const auto& a : r.attributes) out += " " + a.name + "=\"" + xml_escape_attribute(a.value) + "\"";
    out += " />";
    return out;
}

std::string item_definition_json(const ItemRecord& r) {
    std::string out;
    json_record(out, r, "");
    return out;
}

std::string export_items(const std::vector<const ItemRecord*>& items, ExportFormat fmt, const std::string& game_data) {
    std::string out;
    if (fmt == ExportFormat::Json) {
        out = "{\n  \"exported_by\": \"KCD2Trainer-V2\",\n  \"game_data\": ";
        json_string(out, game_data);
        out += ",\n  \"count\": " + std::to_string(items.size()) + ",\n  \"items\": [";
        for (std::size_t i = 0; i < items.size(); ++i) {
            out += i ? ",\n    " : "\n    ";
            json_record(out, *items[i], "    ");
        }
        out += items.empty() ? "]\n}\n" : "\n  ]\n}\n";
        return out;
    }
    out = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<KCD2TrainerItemExport count=\"" + std::to_string(items.size()) +
          "\" game_data=\"" + xml_escape_attribute(game_data) + "\">\n";
    for (const ItemRecord* r : items) {
        std::string src = r->source_path;  // "--" may not appear inside an XML comment
        for (std::size_t p = src.find("--"); p != std::string::npos; p = src.find("--", p)) src.replace(p, 2, "-\u2010");
        out += "  <!-- " + src + " -->\n";
        out += "  " + item_definition_xml(*r) + "\n";
    }
    out += "</KCD2TrainerItemExport>\n";
    return out;
}

std::string export_file_name(ExportFormat fmt, int year, int month, int day, int hour, int minute, int second,
                             int millisecond) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "items_%04d%02d%02d_%02d%02d%02d_%03d.%s", year, month, day, hour, minute, second,
                  millisecond, fmt == ExportFormat::Json ? "json" : "xml");
    return buf;
}

}  // namespace kt::items
