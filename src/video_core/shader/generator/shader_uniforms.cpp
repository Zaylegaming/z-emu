// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cstring>
#include <type_traits>
#include "video_core/pica/shader_setup.h"
#include "video_core/shader/generator/shader_uniforms.h"

namespace Pica::Shader::Generator {

void VSPicaUniformData::SetFromRegs(const Pica::ShaderSetup& setup) {
    for (u32 j = 0; j < setup.uniforms.i.size(); j++) {
        const auto& value = setup.uniforms.i[j];
        i[j] = Common::MakeVec<u32>(value.x, value.y, value.z, value.w);
    }

    // f24 stores its value as a host float, so the registers can be copied as they are.
    static_assert(sizeof(Pica::f24) == sizeof(f32) && std::is_trivially_copyable_v<Pica::f24>);
    static_assert(sizeof(setup.uniforms.f) == sizeof(f));
    std::memcpy(&f, &setup.uniforms.f, sizeof(f));
}

} // namespace Pica::Shader::Generator
