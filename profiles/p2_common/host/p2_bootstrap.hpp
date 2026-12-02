#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace p2_psp {

struct ProfileIdentity {
    std::string id;
    std::string title;
    std::string disc_id;
    std::string save_id;
    std::uint32_t ram_mb{64u};
    std::uint32_t sim_hz{30u};
    bool skip_install_data{true};
};

int run_bootstrap(const ProfileIdentity &identity, int argc, char **argv);

} // namespace p2_psp
