#include <nlohmann/json.hpp>
#include <libslic3r/PrismFlowSlots.hpp>
#include <iostream>
#include <cassert>
using namespace Slic3r;
struct AmsTrayData{int slot_index;};
std::string safe_json_string(const nlohmann::json& obj, const char* key)
{
    auto it = obj.find(key);
    if (it != obj.end() && it->is_string())
        return it->get<std::string>();
    return "";
}

int safe_json_int(const nlohmann::json& obj, const char* key)
{
    auto it = obj.find(key);
    if (it != obj.end() && it->is_number())
        return it->get<int>();
    return 0;
}


int main(){
for(int mask=0;mask<16;mask++){
 nlohmann::json j;std::cin>>j;auto value=j["result"]["value"];
PrismSlots::Layout layout;
    for (const auto& [lane_key, lane_obj] : value.items()) {
        if (!lane_obj.is_object()) {
            continue;
        }

        // Extract lane index from the "lane" field (tool number, 0-based)
        std::string lane_str = safe_json_string(lane_obj, "lane");
        int lane_index = -1;
        if (!lane_str.empty()) {
            try {
                lane_index = std::stoi(lane_str);
            } catch (...) {
                lane_index = -1;
            }
        }

        if (lane_index < 0) {
            continue;
        }

        AmsTrayData tray;
        tray.slot_index = lane_index;
        layout.add(lane_index, safe_json_int(lane_obj,"cfs"), safe_json_int(lane_obj,"cfs_slot"),
                   safe_json_int(lane_obj,"physical_head"));

 }
 assert(layout.complete());
 std::vector<int> stale(16,1);
 layout.apply(stale);
 for(int i=0;i<16;i++){
 assert(layout.visible(i)==(i%4==0||bool(mask&(1<<(i/4)))));
 assert(stale[i]==1+i/4);
 }
 auto duplicate=layout;duplicate.add(0,1,1,1);assert(!duplicate.complete());
 auto broken=layout;broken.head[0]=0;assert(!broken.complete());
 auto rerouted=layout;rerouted.head[0]=3;rerouted.apply(stale);assert(stale[0]==3);
}
std::cout<<"Sync OK: 16 layouts, 256 slots";
}
