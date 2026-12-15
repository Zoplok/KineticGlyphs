#pragma once

#include <string>

namespace KineticGlyphs {

/**
 * Displays a modal native OS dialog allowing the user to edit the UTF-8 text string.
 * Returns true if the user confirmed (OK) and writes the updated UTF-8 text to outUtf8.
 * Returns false if the user cancelled or the dialog could not be opened.
 */
bool ShowTextEditDialog(const std::string& initialUtf8, std::string& outUtf8);

/**
 * Displays a modal native OS file picker filtered to TrueType/OpenType fonts (.ttf, .otf, .ttc).
 * Returns true if the user selected a file and writes the UTF-8 path to outPathUtf8.
 * Returns false if the user cancelled.
 */
bool ShowFontFilePickerDialog(const std::string& initialPathUtf8, std::string& outPathUtf8);

/**
 * Returns the platform's fallback system font path (e.g., arial.ttf on Windows,
 * Helvetica.ttc on macOS).
 */
std::string GetDefaultSystemFontPath();

} // namespace KineticGlyphs
