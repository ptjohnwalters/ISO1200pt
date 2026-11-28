#include "plant_control.h"

namespace hydraulic
{
const std::uint32_t PLANT_OUTPUTS[2] = {
    outputs_for(PLANT_TABLE[0]),
    outputs_for(PLANT_TABLE[1])
};
}
