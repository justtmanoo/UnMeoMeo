#pragma once
#include <string>
#include <vector>

namespace unmeo {

extern const char* const kUnmeoBannerArt;
extern const char* const kUnmeoTitleText;

std::string ansiColor(int r, int g, int b);
std::string ansiWhite();
std::string ansiReset();
std::string mixStatic(const std::vector<std::string>& colors);
std::vector<std::string> mixDynamic(const std::vector<std::string>& colors);
std::vector<std::string> stageGradient();
std::string colorDiagonal(const std::vector<std::string>& grad, const std::string& text);
std::string bannerMerge(const std::string& left, const std::string& right, bool center);
std::string stageSymbol(const std::string& symbol, const std::string& col, const std::string& bracket);
std::string stageLine(const std::string& text, const std::string& symbol);

bool stdoutHasColor();

}
