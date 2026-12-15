#pragma once

#include "hle_arm_cpu.hpp"
#include "hle_elf_loader.hpp"

#include <string>
#include <vector>

namespace inotia3 {

std::vector<std::string> installNativeAccelerators(ArmCpu& cpu, const LoadedElf& elf);

} // namespace inotia3
