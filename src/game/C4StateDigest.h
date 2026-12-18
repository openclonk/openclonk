// Distributed under the ISC license. See COPYING.
#pragma once

#include <string>

class C4Simulation;
std::string StateDigest(const C4Simulation &simulation);
void LogStateDigest(const C4Simulation &simulation);
