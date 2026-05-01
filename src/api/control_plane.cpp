#include "gr4cp/api/control_plane.hpp"

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "gr4cp/app/block_catalog_service.hpp"
#include "gr4cp/app/block_settings_service.hpp"
#include "gr4cp/app/session_service.hpp"
#include "gr4cp/catalog/block_catalog_provider.hpp"
#include "gr4cp/catalog/static_block_catalog_provider.hpp"
#ifdef GR4CP_HAVE_GNURADIO4
#include "gr4cp/catalog/gr4_block_catalog_provider.hpp"
#endif
#include "gr4cp/domain/block_catalog.hpp"
#include "gr4cp/domain/session.hpp"
#include "gr4cp/runtime/block_settings.hpp"
#include "gr4cp/runtime/runtime_manager.hpp"
#include "gr4cp/runtime/stub_runtime_manager.hpp"
#include "gr4cp/storage/in_memory_session_repository.hpp"

namespace gr4cp::api {

namespace {

using Json = nlohmann::json;

// ── JSON serialisation helpers ──────────────────────────────────────────────

Json block_parameter_default_to_json(const domain::BlockParameterDefault& value) {
    return std::visit([](const auto& item) -> Json { return item; }, value);
}

Json block_port_to_json(const domain::BlockPortDescriptor& port) {
    auto body = Json{
        {"name", port.name},
        {"type", port.type},
        {"cardinality_kind",
         port.cardinality_kind == domain::BlockPortCardinalityKind::Dynamic ? "dynamic" : "fixed"},
    };
    if (port.current_port_count.has_value()) body["current_port_count"] = *port.current_port_count;
    if (port.render_port_count.has_value()) body["render_port_count"] = *port.render_port_count;
    if (port.min_port_count.has_value()) body["min_port_count"] = *port.min_port_count;
    if (port.max_port_count.has_value()) body["max_port_count"] = *port.max_port_count;
    if (port.size_parameter.has_value()) body["size_parameter"] = *port.size_parameter;
    if (port.handle_name_template.has_value()) body["handle_name_template"] = *port.handle_name_template;
    return body;
}

Json block_parameter_to_json(const domain::BlockParameterDescriptor& parameter) {
    auto body = Json{
        {"name", parameter.name},
        {"type", parameter.type},
        {"required", parameter.required},
        {"default", block_parameter_default_to_json(parameter.default_value)},
        {"summary", parameter.summary},
    };
    if (parameter.runtime_mutability.has_value()) body["runtime_mutability"] = *parameter.runtime_mutability;
    if (parameter.value_kind.has_value()) body["value_kind"] = *parameter.value_kind;
    if (parameter.enum_choices.has_value()) body["enum_choices"] = *parameter.enum_choices;
    if (parameter.enum_type.has_value()) body["enum_type"] = *parameter.enum_type;
    if (!parameter.enum_labels.empty()) body["enum_labels"] = parameter.enum_labels;
    if (parameter.enum_source.has_value()) body["enum_source"] = *parameter.enum_source;
    if (parameter.ui_hint.has_value()) body["ui_hint"] = *parameter.ui_hint;
    if (parameter.allow_custom_value.has_value()) body["allow_custom_value"] = *parameter.allow_custom_value;
    return body;
}

Json block_to_json(const domain::BlockDescriptor& block) {
    auto inputs = Json::array();
    for (const auto& p : block.inputs) inputs.push_back(block_port_to_json(p));
    auto outputs = Json::array();
    for (const auto& p : block.outputs) outputs.push_back(block_port_to_json(p));
    auto parameters = Json::array();
    for (const auto& p : block.parameters) parameters.push_back(block_parameter_to_json(p));
    return Json{
        {"id", block.id},
        {"name", block.name},
        {"category", block.category},
        {"summary", block.summary},
        {"inputs", std::move(inputs)},
        {"outputs", std::move(outputs)},
        {"parameters", std::move(parameters)},
    };
}

Json blocks_to_json(const std::vector<domain::BlockDescriptor>& blocks) {
    auto body = Json::array();
    for (const auto& b : blocks) body.push_back(block_to_json(b));
    return body;
}

Json session_to_json(const domain::Session& session) {
    return Json{
        {"id", session.id},
        {"name", session.name},
        {"state", domain::to_string(session.state)},
        {"created_at", domain::format_timestamp_utc(session.created_at)},
        {"updated_at", domain::format_timestamp_utc(session.updated_at)},
        {"last_error", session.last_error ? Json(*session.last_error) : Json(nullptr)},
    };
}

Json sessions_to_json(const std::vector<domain::Session>& sessions) {
    auto body = Json::array();
    for (const auto& s : sessions) body.push_back(session_to_json(s));
    return body;
}

Json block_settings_update_to_json(const app::BlockSettingsUpdateResult& result) {
    return Json{
        {"session_id", result.session_id},
        {"block", result.block},
        {"applied_via", result.applied_via},
        {"accepted", result.accepted},
    };
}

// ── Argument parsing helpers ─────────────────────────────────────────────────

Json parse_json_body(const std::string& body) {
    try {
        return Json::parse(body);
    } catch (const Json::parse_error&) {
        throw app::ValidationError("request body must be valid JSON");
    }
}

runtime::BlockSettingsMode parse_settings_mode(const std::string& mode) {
    if (mode.empty() || mode == "staged") return runtime::BlockSettingsMode::Staged;
    if (mode == "immediate") return runtime::BlockSettingsMode::Immediate;
    throw app::ValidationError("mode must be 'staged' or 'immediate'");
}

}  // namespace

// ── ControlPlane::Impl ───────────────────────────────────────────────────────

struct ControlPlane::Impl {
    // Owned dependencies (non-null when ControlPlane owns the objects)
    std::unique_ptr<catalog::BlockCatalogProvider> owned_catalog;
    std::unique_ptr<runtime::RuntimeManager> owned_runtime;

    storage::InMemorySessionRepository repository;
    app::SessionService session_service;
    app::BlockSettingsService block_settings_service;
    app::BlockCatalogService block_catalog_service;

    Impl(catalog::BlockCatalogProvider& cat, runtime::RuntimeManager& rt)
        : session_service(repository, rt)
        , block_settings_service(repository, rt)
        , block_catalog_service(cat) {}
};

// ── Constructors / destructor ────────────────────────────────────────────────

ControlPlane::ControlPlane()
#ifdef GR4CP_HAVE_GNURADIO4
    : ControlPlane(std::make_unique<catalog::Gr4BlockCatalogProvider>(),
                   std::make_unique<runtime::StubRuntimeManager>()) {}
#else
    : ControlPlane(std::make_unique<catalog::StaticBlockCatalogProvider>(),
                   std::make_unique<runtime::StubRuntimeManager>()) {}
#endif

ControlPlane::ControlPlane(std::unique_ptr<catalog::BlockCatalogProvider> cat,
                           std::unique_ptr<runtime::RuntimeManager> rt) {
    auto* cat_ptr = cat.get();
    auto* rt_ptr = rt.get();
    impl_ = std::make_unique<Impl>(*cat_ptr, *rt_ptr);
    impl_->owned_catalog = std::move(cat);
    impl_->owned_runtime = std::move(rt);
}

ControlPlane::ControlPlane(catalog::BlockCatalogProvider& cat, runtime::RuntimeManager& rt)
    : impl_(std::make_unique<Impl>(cat, rt)) {}

ControlPlane::~ControlPlane() = default;

// ── Block catalog ────────────────────────────────────────────────────────────

std::string ControlPlane::list_blocks() {
    return blocks_to_json(impl_->block_catalog_service.list()).dump();
}

std::string ControlPlane::get_block(const std::string& id) {
    return block_to_json(impl_->block_catalog_service.get(id)).dump();
}

// ── Sessions ─────────────────────────────────────────────────────────────────

std::string ControlPlane::list_sessions() {
    return sessions_to_json(impl_->session_service.list()).dump();
}

std::string ControlPlane::create_session(const std::string& name, const std::string& grc) {
    if (grc.empty()) throw app::ValidationError("grc must be a non-empty string");
    return session_to_json(impl_->session_service.create(name, grc)).dump();
}

std::string ControlPlane::get_session(const std::string& id) {
    return session_to_json(impl_->session_service.get(id)).dump();
}

void ControlPlane::delete_session(const std::string& id) {
    impl_->session_service.remove(id);
}

std::string ControlPlane::start_session(const std::string& id) {
    return session_to_json(impl_->session_service.start(id)).dump();
}

std::string ControlPlane::stop_session(const std::string& id) {
    return session_to_json(impl_->session_service.stop(id)).dump();
}

std::string ControlPlane::restart_session(const std::string& id) {
    return session_to_json(impl_->session_service.restart(id)).dump();
}

// ── Block settings ───────────────────────────────────────────────────────────

std::string ControlPlane::get_block_settings(const std::string& session_id,
                                              const std::string& block_name) {
    return Json{{"settings", impl_->block_settings_service.get(session_id, block_name)}}.dump();
}

std::string ControlPlane::update_block_settings(const std::string& session_id,
                                                 const std::string& block_name,
                                                 const std::string& settings_json,
                                                 const std::string& mode) {
    const auto patch = parse_json_body(settings_json);
    const auto result = impl_->block_settings_service.update(
        session_id, block_name, patch, parse_settings_mode(mode));
    return block_settings_update_to_json(result).dump();
}

}  // namespace gr4cp::api
