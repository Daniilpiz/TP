#pragma once
#include "Model.h"
#include <cstddef>

namespace ms::ui {
void init();
void banner();
void help();
void showProject(const Project& p);
void showRoll(const Project& p, std::size_t track);
void progress(double pos, double total, const Project& p);
void renderProgress(double p);
int  keyHit();
} // namespace ms::ui