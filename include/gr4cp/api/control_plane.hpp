#pragma once

#include <memory>
#include <string>

namespace gr4cp {
namespace catalog {
class BlockCatalogProvider;
}
namespace runtime {
class RuntimeManager;
}
}  // namespace gr4cp

namespace gr4cp::api {

class ControlPlane {
public:
    // Default constructor: StubRuntimeManager + StaticBlockCatalogProvider
    ControlPlane();

    // Inject owned implementations
    ControlPlane(std::unique_ptr<catalog::BlockCatalogProvider>,
                 std::unique_ptr<runtime::RuntimeManager>);

    // Inject non-owned references (useful for testing)
    ControlPlane(catalog::BlockCatalogProvider&, runtime::RuntimeManager&);

    ~ControlPlane();

    std::string list_blocks();
    std::string get_block(const std::string& id);

    std::string list_sessions();
    std::string create_session(const std::string& name, const std::string& grc);
    std::string get_session(const std::string& id);
    void delete_session(const std::string& id);
    std::string start_session(const std::string& id);
    std::string stop_session(const std::string& id);
    std::string restart_session(const std::string& id);

    std::string get_block_settings(const std::string& session_id, const std::string& block_name);
    std::string update_block_settings(const std::string& session_id,
                                      const std::string& block_name,
                                      const std::string& settings_json,
                                      const std::string& mode);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace gr4cp::api
