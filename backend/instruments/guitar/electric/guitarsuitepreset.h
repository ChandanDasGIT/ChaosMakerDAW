#pragma once

#include "instruments/guitar/electric/pedalslot.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct PedalPresetData {
    std::string type;
    bool bypassed = false;
    std::unordered_map<std::string, float> parameters;
    std::string irPath;
};

struct GuitarSuitePresetData {
    std::string format = "GuitarSuitePreset";
    int version = 1;
    std::string name;
    bool edited = false;                   // changed since the preset of that name was loaded (sessions)
    double inputTrimDb = 0.0;
    std::vector<PedalPresetData> pedals;
};

class GuitarSuitePreset {
public:
    static constexpr std::size_t MaxPresetFileSize = 1024 * 1024; // 1 MB limit
    static constexpr std::string_view FolderNotMade = "Could not create GuitarSuite preset folder.";
    static constexpr std::string_view SaveNotLocal = "GuitarSuite presets must be saved to a local file.";
    static constexpr std::string_view LoadNotLocal = "GuitarSuite presets must be loaded from a local file.";
    static constexpr std::string_view TooLarge = "GuitarSuite preset is too large.";
    static constexpr std::string_view UnknownFactory = "Unknown GuitarSuite factory preset.";
    static constexpr std::string_view FactoryNotOpened = "Could not open GuitarSuite factory preset.";
    static std::string notFound(const std::string& path) { return "GuitarSuite preset not found: " + path; }

    static std::optional<GuitarSuitePresetData> parse(
        std::string_view jsonString,
        const std::string& baseDirectory = {},
        std::string* errorMessage = nullptr);

    static std::string serialize(
        const GuitarSuitePresetData& preset,
        const std::string& baseDirectory = {});

    static bool loadFromFile(
        const std::string& filePath,
        GuitarSuitePresetData& outData,
        std::string* errorMessage = nullptr);

    static bool saveToFile(
        const std::string& filePath,
        const GuitarSuitePresetData& preset,
        std::string* errorMessage = nullptr);

    // Build slots from parsed preset data.
    // Handles cabinet reuse, parameter application, and ID numbering.
    static bool instantiateSlots(
        const GuitarSuitePresetData& preset,
        int& nextId,
        const std::vector<std::shared_ptr<PedalSlot>>& existingSlots,
        double sampleRate,
        bool keepCalibrationAndCabinet,
        std::vector<std::shared_ptr<PedalSlot>>& outSlots,
        std::string* errorMessage = nullptr);

    // Extract preset data from active slots and input trim
    static GuitarSuitePresetData extractPresetData(
        const std::vector<std::shared_ptr<PedalSlot>>& slots,
        double inputTrimDb,
        const std::string& name = {},
        bool edited = false);
};
