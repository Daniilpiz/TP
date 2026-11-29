#pragma once
#include "Model.h"
#include "Synth.h"
#include <string>

namespace ms {
void    saveProject(const Project& p, const std::string& path);
Project loadProject(const std::string& path);
void    writeWav(const std::string& path, const AudioBuffer& buf);
void    writeWavPcm(const std::string& path, const std::vector<std::int16_t>& pcm, int sr, int ch);
} // namespace ms