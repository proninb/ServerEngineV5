#pragma once
#include "model.hpp"
#include <string_view>
namespace v5lab {
// Synthetic workload only. Paths are opaque, already-resolved endpoint IDs.
inline Input fixture(std::string_view kind,id n,id width) {
    require(n>0&&width>0&&width<=10000,"fixture dimensions");
    Input in;in.files=17;
    id shared=kind=="unique"?0:kind=="mixed"?n/2:n;
    id shared_types=std::min<id>(shared,8);
    auto type=[&](id t){id first=narrow(in.rules.size());for(id j=0;j<width;++j){id fixed=(j%11==0&&n>1)?1:0;in.rules.push_back({fixed,j+1,j+1,(j+t)%in.files+1});}in.types.push_back({t+1,first,width});};
    for(id t=0;t<shared_types;++t)type(t);
    for(id i=0;i<n;++i){id t;if(i<shared)t=i%shared_types+1;else{t=narrow(in.types.size()+1);type(t-1);}in.objects.push_back({narrow(std::size_t(n)+i+1),t});}
    for(id i=0;i<n;++i){id o=i+1;if(kind=="exceptions"||i%13==0){id path=kind=="exceptions"?(i%width+1):1;in.explicit_links.push_back({{(o%n)+1,width+1},{o,path},in.files});}if(i%37==0)in.explicit_links.push_back({{o,width+1},{o,width+2},1});}
    return in;
}
} // namespace v5lab
