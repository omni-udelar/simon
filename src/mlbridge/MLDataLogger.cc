#include "MLDataLogger.h"
#include <iostream>
#include <fstream>
#include "cnpy.h"
#include "common/BuildTopology.h"
#include "gnpy/NetworkQoTState.h"

namespace optical_network {
namespace ml {

MLDataLogger::MLDataLogger() : initialized_(false) {}

MLDataLogger::~MLDataLogger() {
    finish();
}

void MLDataLogger::init(const std::string& filename) {
    filename_ = filename;
    initialized_ = true;
    std::cout << "MLDataLogger initialized. Will save to: " << filename_ << std::endl;
}


void MLDataLogger::takePhotoBefore(const RequestFeature& req, 
                                   const ::BuildTopology& topo, 
                                   const ::NetworkQoTState* qotState) {
    if (!initialized_) return;
    current_request_ = req;
    
    before_links_.clear();
    before_nodes_.clear();

    const TopologyData& tData = topo.getTopology();
    
    float min_gsnr = 99.0;
    int active_lps = 0;
    
    if (qotState) {
        active_lps = qotState->activeLightpaths.size();
        for (const auto& kv : qotState->activeLightpaths) {
            if (kv.second.finalGsnrDb < min_gsnr && kv.second.finalGsnrDb > -90.0) {
                min_gsnr = kv.second.finalGsnrDb;
            }
        }
    }

    int total_slots = 0;
    float max_occ_ratio = 0.0f;

    for (const auto& uptr : tData.allLinks) {
        const Link& l = *uptr;
        LinkFeature lf;
        lf.link_id = l.srcModule + "->" + l.dstModule;
        lf.length_km = l.length;
        lf.num_intermediates = l.intermediates.size();
        
        int occ = l.slots.count();
        total_slots += occ;
        lf.slot_occupancy_ratio = (l.slots.size() > 0) ? (float)occ / (float)l.slots.size() : 0.0f;
        if (lf.slot_occupancy_ratio > max_occ_ratio) {
            max_occ_ratio = lf.slot_occupancy_ratio;
        }
        
        lf.avg_gsnr_db = 0.0f;
        lf.total_ase_w = 0.0f;
        lf.total_nli_w = 0.0f;

        if (qotState) {
            // Check span in gnpy
            auto it = qotState->spans.find(lf.link_id);
            if (it != qotState->spans.end()) {
                // To get channel stats, we can look at elementStates for the dstNode or just sum up
                // For simplicity, we just look at the output channels of the srcNode for this degree
                auto nIt = qotState->nodeStates.find(l.srcModule);
                if (nIt != qotState->nodeStates.end()) {
                    auto degIt = nIt->second.outputChannels.find(l.dstModule);
                    if (degIt != nIt->second.outputChannels.end()) {
                        float sum_gsnr = 0.0f;
                        int count = 0;
                        for (const auto& chKv : degIt->second) {
                            lf.total_ase_w += chKv.second.aseW;
                            lf.total_nli_w += chKv.second.nliW;
                            sum_gsnr += chKv.second.gsnrDb();
                            count++;
                        }
                        if (count > 0) lf.avg_gsnr_db = sum_gsnr / count;
                    }
                }
            }
        }
        before_links_.push_back(lf);
    }
    
    before_global_.active_lightpaths = active_lps;
    before_global_.global_min_gsnr = min_gsnr;
    before_global_.total_slots_used = total_slots;
    before_global_.feasible_count = active_lps; // Simplification
    before_global_.occ_max_net = max_occ_ratio;
}

void MLDataLogger::updateRequestFeatures(int slots, int start_slot, int hops, float length_km, const std::string& mod, float launch_power_dbm) {
    current_request_.req_num_slots = slots;
    current_request_.req_start_slot = start_slot;
    current_request_.req_path_hops = hops;
    current_request_.req_path_length_km = length_km;
    current_request_.req_modulation = mod;
    current_request_.req_launch_power_dbm = launch_power_dbm;
}

void MLDataLogger::takePhotoAfterAndLog(int gnpy_label, float osnr01nmDb, float requiredOsnrDb) {
    if (!initialized_) return;
    
    // 1. Label
    out_gnpy_labels_.push_back(gnpy_label);
    
    // 2. Request Features
    out_req_src_.push_back(current_request_.req_src);
    out_req_dst_.push_back(current_request_.req_dst);
    out_req_rate_gbps_.push_back(current_request_.req_rate_gbps);
    out_req_num_slots_.push_back(current_request_.req_num_slots);
    out_req_start_slot_.push_back(current_request_.req_start_slot);
    out_req_path_hops_.push_back(current_request_.req_path_hops);
    out_req_path_length_km_.push_back(current_request_.req_path_length_km);
    out_req_modulation_.push_back(current_request_.req_modulation);
    out_req_launch_power_dbm_.push_back(current_request_.req_launch_power_dbm);

    // 3. Global Features
    out_active_lightpaths_.push_back(before_global_.active_lightpaths);
    out_global_min_gsnr_.push_back(before_global_.global_min_gsnr);
    out_total_slots_used_.push_back(before_global_.total_slots_used);
    out_feasible_count_.push_back(before_global_.feasible_count);
    out_occ_max_net_.push_back(before_global_.occ_max_net);

    // Diagnostics
    out_lp_osnr01nm_db_.push_back(osnr01nmDb);
    out_lp_required_osnr_db_.push_back(requiredOsnrDb);

    // 4. Link Features (2D arrays: Samples x Links)
    std::vector<float> row_gsnr;
    std::vector<float> row_ase;
    std::vector<float> row_nli;
    std::vector<float> row_occ;
    std::vector<std::string> row_id;
    for (const auto& link : before_links_) {
        row_id.push_back(link.link_id);
        row_gsnr.push_back(link.avg_gsnr_db);
        row_ase.push_back(link.total_ase_w);
        row_nli.push_back(link.total_nli_w);
        row_occ.push_back(link.slot_occupancy_ratio);
    }
    out_link_id_.push_back(row_id);
    out_link_avg_gsnr_db_.push_back(row_gsnr);
    out_link_total_ase_w_.push_back(row_ase);
    out_link_total_nli_w_.push_back(row_nli);
    out_link_slot_occupancy_.push_back(row_occ);
}

void MLDataLogger::finish() {
    if (!initialized_ || out_gnpy_labels_.empty()) return;

    std::string base_dir = filename_;
    if (base_dir.size() > 3 && base_dir.substr(base_dir.size()-3) == ".h5") {
        base_dir = base_dir.substr(0, base_dir.size()-3);
    }
    
    // Create directory if it doesn't exist (using system call for simplicity)
    std::string cmd = "mkdir -p " + base_dir;
    int ret = system(cmd.c_str());
    (void)ret;

    try {
        // 1. Write requests_and_globals.csv
        std::ofstream req_file(base_dir + "/requests_and_globals.csv");
        req_file << "sample_id,gnpy_label,req_src,req_dst,req_rate_gbps,req_num_slots,req_start_slot,"
                 << "req_path_hops,req_path_length_km,req_modulation,req_launch_power_dbm,occ_max_net,"
                 << "lp_osnr01nm_db,lp_required_osnr_db,active_lightpaths,global_min_gsnr,"
                 << "total_slots_used,feasible_count\n";
                 
        for (size_t i = 0; i < out_gnpy_labels_.size(); ++i) {
            req_file << i << "," << out_gnpy_labels_[i] << ","
                     << out_req_src_[i] << "," << out_req_dst_[i] << ","
                     << out_req_rate_gbps_[i] << "," << out_req_num_slots_[i] << ","
                     << out_req_start_slot_[i] << "," << out_req_path_hops_[i] << ","
                     << out_req_path_length_km_[i] << "," << out_req_modulation_[i] << ","
                     << out_req_launch_power_dbm_[i] << "," << out_occ_max_net_[i] << ","
                     << out_lp_osnr01nm_db_[i] << "," << out_lp_required_osnr_db_[i] << ","
                     << out_active_lightpaths_[i] << "," << out_global_min_gsnr_[i] << ","
                     << out_total_slots_used_[i] << "," << out_feasible_count_[i] << "\n";
        }
        req_file.close();

        // 2. Write link_ids.txt (columns for the matrices)
        if (!out_link_id_.empty() && !out_link_id_[0].empty()) {
            std::ofstream id_file(base_dir + "/link_ids.txt");
            for (const auto& id : out_link_id_[0]) {
                id_file << id << "\n";
            }
            id_file.close();
        }

        // 3. Write matrices to .npy
        size_t n_samples = out_gnpy_labels_.size();
        size_t n_links = (n_samples > 0) ? out_link_avg_gsnr_db_[0].size() : 0;

        if (n_samples > 0 && n_links > 0) {
            std::vector<float> flat_gsnr(n_samples * n_links);
            std::vector<float> flat_ase(n_samples * n_links);
            std::vector<float> flat_nli(n_samples * n_links);
            std::vector<float> flat_occ(n_samples * n_links);

            for (size_t i = 0; i < n_samples; ++i) {
                for (size_t j = 0; j < n_links; ++j) {
                    flat_gsnr[i * n_links + j] = out_link_avg_gsnr_db_[i][j];
                    flat_ase[i * n_links + j]  = out_link_total_ase_w_[i][j];
                    flat_nli[i * n_links + j]  = out_link_total_nli_w_[i][j];
                    flat_occ[i * n_links + j]  = out_link_slot_occupancy_[i][j];
                }
            }

            cnpy::npy_save(base_dir + "/link_gsnr.npy", &flat_gsnr[0], {n_samples, n_links}, "w");
            cnpy::npy_save(base_dir + "/link_ase.npy", &flat_ase[0], {n_samples, n_links}, "w");
            cnpy::npy_save(base_dir + "/link_nli.npy", &flat_nli[0], {n_samples, n_links}, "w");
            cnpy::npy_save(base_dir + "/link_occ.npy", &flat_occ[0], {n_samples, n_links}, "w");
        }

        std::cout << "MLDataLogger: Successfully wrote " << out_gnpy_labels_.size() 
                  << " samples to directory " << base_dir << std::endl;
                  
        out_gnpy_labels_.clear();
    } catch (const std::exception& err) {
        std::cerr << "Data Export Error: " << err.what() << std::endl;
    }
}

} // namespace ml
} // namespace optical_network
