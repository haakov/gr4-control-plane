#include <emscripten/bind.h>

#include "gr4cp/api/control_plane.hpp"

using namespace emscripten;
using gr4cp::api::ControlPlane;

EMSCRIPTEN_BINDINGS(gr4cp) {
    class_<ControlPlane>("ControlPlane")
        .constructor()
        .function("listBlocks", &ControlPlane::list_blocks)
        .function("getBlock", &ControlPlane::get_block)
        .function("listSessions", &ControlPlane::list_sessions)
        .function("createSession", &ControlPlane::create_session)
        .function("getSession", &ControlPlane::get_session)
        .function("deleteSession", &ControlPlane::delete_session)
        .function("startSession", &ControlPlane::start_session)
        .function("stopSession", &ControlPlane::stop_session)
        .function("restartSession", &ControlPlane::restart_session)
        .function("getBlockSettings", &ControlPlane::get_block_settings)
        .function("updateBlockSettings", &ControlPlane::update_block_settings);
}
