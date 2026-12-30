#ifndef MLDATALOGGER_H_
#define MLDATALOGGER_H_

#include <omnetpp.h>
#include <string>
#include <vector>

// We will save to Numpy .npy format.

class BuildTopology;
class NetworkQoTState;

namespace optical_network {
namespace ml {

struct LinkFeature {
    std::string link_id;
    float length_km;
    int num_intermediates;
    float slot_occupancy_ratio;
    float avg_gsnr_db;
    float total_ase_w;
    float total_nli_w;
};

struct NodeFeature {
    std::string node_id;
    int node_type; // 0=Transceiver, 1=OXC, 2=ROADM
    int num_degrees;
    float worst_margin_db;
};

struct GlobalFeature {
    int active_lightpaths;
    float global_min_gsnr;
    int total_slots_used;
    int feasible_count;
    float occ_max_net;
};

struct RequestFeature {
    std::string req_src;
    std::string req_dst;
    float req_rate_gbps;
    int req_num_slots;
    int req_start_slot;
    int req_path_hops;
    float req_path_length_km;
    std::string req_modulation;
    float req_launch_power_dbm;
};

class MLDataLogger {
  private:
    std::string filename_;
    bool initialized_;

    // Accumulated data across all samples (for final dump)
    std::vector<int> out_gnpy_labels_;
    
    // Request Features Arrays
    std::vector<std::string> out_req_src_;
    std::vector<std::string> out_req_dst_;
    std::vector<float> out_req_rate_gbps_;
    std::vector<int> out_req_num_slots_;
    std::vector<int> out_req_start_slot_;
    std::vector<int> out_req_path_hops_;
    std::vector<float> out_req_path_length_km_;
    std::vector<std::string> out_req_modulation_;
    std::vector<float> out_req_launch_power_dbm_;

    // Global Features Arrays
    std::vector<int> out_active_lightpaths_;
    std::vector<float> out_global_min_gsnr_;
    std::vector<int> out_total_slots_used_;
    std::vector<int> out_feasible_count_;
    std::vector<float> out_occ_max_net_;

    // Diagnostics Arrays
    std::vector<float> out_lp_osnr01nm_db_;      // OSNR at the receiver, 0.1 nm
    std::vector<float> out_lp_required_osnr_db_; // the operational mode's required OSNR, 0.1 nm

    // For Links and Nodes, we will have vectors of vectors (Samples x Links)
    std::vector<std::vector<float>> out_link_avg_gsnr_db_;
    std::vector<std::vector<float>> out_link_total_ase_w_;
    std::vector<std::vector<float>> out_link_total_nli_w_;
    std::vector<std::vector<float>> out_link_slot_occupancy_;
    std::vector<std::vector<std::string>> out_link_id_;

    // Temporary storage for current "Foto Antes"
    std::vector<LinkFeature> before_links_;
    std::vector<NodeFeature> before_nodes_;
    GlobalFeature before_global_;
    RequestFeature current_request_;

  public:
    MLDataLogger();
    ~MLDataLogger();

    void init(const std::string& filename);
    
    // Captures the snapshot before physical allocation
    void takePhotoBefore(const RequestFeature& req, 
                         const ::BuildTopology& topo, 
                         const ::NetworkQoTState* qotState);
                         
    void updateRequestFeatures(int slots, int start_slot, int hops, float length_km, const std::string& mod, float launch_power_dbm = 0.0f);
    
    // Add current snapshot to accumulation arrays with its label and diagnostics
    void takePhotoAfterAndLog(int gnpy_label, float osnr01nmDb = -99.0f, float requiredOsnrDb = -99.0f);
    
    // Dumps all accumulated data into files
    void finish();
};

} // namespace ml
} // namespace optical_network

#endif // MLDATALOGGER_H_
