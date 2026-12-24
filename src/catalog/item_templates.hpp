// ItemTemplates: item definitions as text for the clipboard and for export files. The XML form
// reproduces the record's own element (kind + every attribute in file order); the JSON form adds
// what the trainer derived (category, type, localized names, source). Pure - writing the file is
// ItemRepository's job, on its own worker thread.
#pragma once
#include <string>
#include <vector>

#include "catalog/item_model.hpp"

namespace kt::items {

enum class ExportFormat { Json, Xml };

std::string item_definition_xml(const ItemRecord& r);
std::string item_definition_json(const ItemRecord& r);
// A complete export document for `items`; `game_data` names the data it came from.
std::string export_items(const std::vector<const ItemRecord*>& items, ExportFormat fmt, const std::string& game_data);
std::string export_file_name(ExportFormat fmt, int year, int month, int day, int hour, int minute, int second,
                             int millisecond);

}  // namespace kt::items
