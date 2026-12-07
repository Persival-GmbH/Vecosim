// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "fmi/fmi2_fmu.h"
#include "fmi/fmu_checks.h"
#include "fmi/load_error.h"
#include "fmi/shared_library.h"

namespace vecosim::fmi {

std::unique_ptr<Fmu> LoadFmu(FmuArchive archive, ModelDescription model_description, std::string instance_name, report::Reporter& reporter) {
    const std::string source = archive.Source();
    if (model_description.fmi_version != FmiVersion::kFmi2) {
        ThrowLoadError(source, "FMI 3.0 FMUs are not supported yet.", "Use an FMI 2.0 version of the FMU.");
    }
    if (!model_description.co_simulation) {
        ThrowLoadError(source, "The FMU does not support Co-Simulation.", "Vecosim runs Co-Simulation FMUs only; export the model as an FMI 2.0 Co-Simulation FMU.");
    }
    if (auto problem = CheckBinary(archive, model_description)) {
        throw LoadError(std::move(*problem));
    }
    SharedLibrary library = SharedLibrary::Load(archive.BinaryPath(model_description.co_simulation->model_identifier), source);
    const Fmi2Functions functions = ResolveFmi2Functions(library, source);
    const char* const version = functions.get_version();
    if (version == nullptr || std::string_view(version) != "2.0") {
        ThrowLoadError(source, "The FMU's binary implements FMI version \"" + std::string(version != nullptr ? version : "") + "\" instead of 2.0.",
                       "The binary does not belong to the model description; ask the FMU's supplier for a consistent FMU.");
    }
    // FMUs append file names to the resource location in different ways; a trailing separator suits all of them.
    std::string resource_location = archive.ResourcesUri() + "/";
    return std::make_unique<Fmi2Fmu>(functions, std::move(model_description), std::move(instance_name), std::move(resource_location), reporter, std::move(library),
                                     std::move(archive));
}

}  // namespace vecosim::fmi
