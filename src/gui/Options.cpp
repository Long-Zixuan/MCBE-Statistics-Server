#include "Options.h"
#include "imgui.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <shlobj.h>
#include <string>
#include <vector>

#include "Global.h"
#include "api/Logger.h"

using nlohmann::json;

namespace brd {
// --- Option defs ---
namespace Options {
Option<bool> showImGui = true;
Option<float> fontSize = 1.0f;
Option<int> uiKey = ImGuiKey_F3;
Option<bool> showGameData = false;

std::string optionsDir;
std::string optionsFile;
} // namespace Options

static std::vector<IOption *> options;

bool Options::init() 
{
  options.clear();
  options.push_back(&showImGui);
  options.push_back(&fontSize);
  options.push_back(&uiKey);
  options.push_back(&showGameData);

  if (optionsDir.empty()) 
  {
    optionsDir = Global::GetBRDRaomingPath();
    Logger::log("Settings Path: %s", optionsDir.c_str());
    if (optionsDir.empty()) 
    {
      return false;
    }
    optionsFile = optionsDir + "\\LMSS.json";
  }

  if (!std::filesystem::exists(optionsDir)) 
  {
    if (!std::filesystem::create_directories(optionsDir)) 
    {
      Logger::log("Failed to create options directory: %s", optionsDir.c_str());
      return false;
    }
  }
  if (!std::filesystem::is_directory(optionsDir)) {
    Logger::log("optionsDir not a directory: %s", optionsDir.c_str());
    return false;
  }
  return true;
}

bool Options::load() {
  if (!std::filesystem::exists(optionsFile)) 
  {
    return save();
  }
  if (!std::filesystem::is_regular_file(optionsFile)) 
  {
    return false;
  }

  json data;
  try {
    std::ifstream ifs(optionsFile, std::ifstream::binary);
    if (!ifs) 
    {
      return save();
    }
    ifs >> data;
  } catch (...) {
    return false;
  }

  if (data.contains("showImGui"))
    showImGui = data["showImGui"];
  if (data.contains("uiKey")) {
    int key = data["uiKey"];
    // Migrate the legacy F6 default to the new F3 default.
    if (key == ImGuiKey_F6)
      key = ImGuiKey_F3;
    uiKey = key;
  }
  if (data.contains("fontSize"))
    fontSize = data["fontSize"];
  if (data.contains("showGameData"))
    showGameData = data["showGameData"];

  return true;
}

bool Options::save() {
  json data;
  data["showImGui"] = showImGui.get();
  data["uiKey"] = uiKey.get();
  data["fontSize"] = fontSize.get();
  data["showGameData"] = showGameData.get();

  try {
    std::ofstream ofs(optionsFile,
                      std::ofstream::binary | std::ofstream::trunc);
    if (!ofs) 
    {
      Logger::log("Failed to open options file for write: %s",
                  optionsFile.c_str());
      return false;
    }
    ofs << std::setw(4) << data << '\n';
  } 
  catch (...) 
  {
    return false;
  }
  return true;
}

void Options::record() 
{
  for (auto opt : options)
    opt->record();
}

bool Options::isDirty() 
{
  for (auto opt : options) 
  {
    if (opt->isChanged())
      return true;
  }
  return false;
}
} // namespace brd
