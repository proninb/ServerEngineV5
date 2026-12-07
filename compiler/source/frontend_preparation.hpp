#pragma once
// PUBLISH-local acquisition. The catalog's original order is authoritative.
// No content interning, no mutable global state, no macro context sharing.
#include "source_tokens.hpp"
namespace v5::source {
struct ReadLexMetrics {
    double registration_ms=0, worker_wall_ms=0, read_work_ms=0, lex_work_ms=0;
};
inline Store acquire_read_lex(const fs::path& root_path,const std::vector<Entry>& entries,unsigned workers,ReadLexMetrics* metrics=nullptr){
    if(entries.empty()||!workers||workers>64)throw std::runtime_error("invalid acquisition configuration");
    auto started=Clock::now();
    auto root=fs::canonical(root_path);Store result;
    std::unordered_map<std::string,u32> paths;paths.reserve(entries.size());
    result.files.reserve(entries.size());result.occurrences.reserve(entries.size());
    for(const auto& e:entries){
        if(e.role!='H'&&e.role!='S')throw std::runtime_error("invalid source role");
        auto existing=paths.find(e.path);
        if(existing!=paths.end()){result.occurrences.push_back({existing->second,e.role});continue;}
        auto f=narrow(result.files.size());paths.emplace(e.path,f);
        result.files.push_back({e.path,f});result.occurrences.push_back({f,e.role});
    }
    result.blobs.resize(result.files.size());
    struct WorkStat{double read=0,lex=0;bool read_complete=false;std::exception_ptr error;};
    std::vector<WorkStat> stats(result.files.size());
    auto registration_ms=elapsed(started);
    std::atomic<std::size_t> next{0};
    auto work=[&]{for(;;){auto i=next.fetch_add(1,std::memory_order_relaxed);if(i>=result.files.size())return;
        auto& b=result.blobs[i];auto& st=stats[i];
        try{auto t=Clock::now();b.raw=read_file(checked_path(root,result.files[i].path));st.read=elapsed(t);st.read_complete=true;t=Clock::now();lex(b);st.lex=elapsed(t);}
        catch(...){st.error=std::current_exception();}
    }};
    auto n=std::min<std::size_t>(workers,result.files.size());started=Clock::now();
    if(n==1)work();else{std::vector<std::jthread> pool;pool.reserve(n);for(std::size_t i=0;i<n;++i)pool.emplace_back(work);}
    auto wall=elapsed(started);
    // Preserve baseline diagnostic precedence: all acquisition errors first,
    // in catalog order, then lexer errors in catalog order.
    // A separate read completion flag is needed because zero-duration clocks
    // are valid. Use a dedicated phase marker, not the duration.
    for(std::size_t i=0;i<stats.size();++i){if(!stats[i].error||stats[i].read_complete)continue;try{std::rethrow_exception(stats[i].error);}catch(const std::exception& e){throw std::runtime_error(result.files[i].path+": "+e.what());}}
    for(std::size_t i=0;i<stats.size();++i){if(!stats[i].error)continue;try{std::rethrow_exception(stats[i].error);}catch(const Error& e){throw std::runtime_error(result.files[i].path+":"+std::to_string(e.offset)+": "+e.what());}catch(const std::exception& e){throw std::runtime_error(result.files[i].path+": "+e.what());}}
    ReadLexMetrics m;m.registration_ms=registration_ms;m.worker_wall_ms=wall;
    for(const auto& st:stats){m.read_work_ms+=st.read;m.lex_work_ms+=st.lex;}
    result.metrics.read_bytes=result.raw_bytes();
    // Work time sums can exceed wall time. Do not add these to acquisition wall time.
    result.metrics.read_ms=m.read_work_ms;result.metrics.lex_ms=m.lex_work_ms;result.metrics.intern_ms=registration_ms;
    if(metrics)*metrics=m;
    return result;
}
}
