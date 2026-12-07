#pragma once
#include "mapping.hpp"
namespace v5abi {
// Independent native compiler oracle. Field offsets measured using real C++
// objects; defaults applied by ordinary typed assignments. Explicit links win
// by overwriting defaults, independently of Prepared exclusions.
template<std::size_t N> std::vector<std::byte> oracle(const Input& in,const Layout& l){
    Block<N> b;const auto start=reinterpret_cast<std::uintptr_t>(&b);auto off=[&](const auto& x){return bound(reinterpret_cast<std::uintptr_t>(&x)-start);};const id vals=off(b.values),refs=off(b.slots),chain=off(b.chain);const id ref=refs+static_cast<id>(sizeof(b.slots));require(ref==l.native_ref&&sizeof(b)==l.stride,"oracle ABI");
    std::vector<std::byte> out(l.total);auto address=[&](id o,id p){require(o&&o<=l.objects&&p&&p<=N,"oracle source");return base+word(o-1)*sizeof(b)+vals+word(p-1)*8;};
    for(id o=1;o<=l.objects;++o){Block<N> native;native.stamp=o;native.flags=0xA5;native.cells[0].samples[0]=1;native.cells[0].samples[1]=2;native.cells[0].status=0x1234;native.values[0]=word(o)*17+3;native.values[N-2]=word(o)*31+7;native.payload.raw=0xFEDCBA98;for(auto rule:rules_for(in,o))native.slots[rule.target_path-1]=reinterpret_cast<word*>(static_cast<std::uintptr_t>(address(rule.source_root?rule.source_root:o,rule.source_path)));id r=l.root(o);std::memcpy(out.data()+r,&native,sizeof native);put(out,r+ref,address(o,1));}
    for(auto link:in.explicit_links)put(out,l.root(link.target.object)+refs+(link.target.path-1)*8,address(link.source.object,link.source.path));
    for(id o=1;o<=l.objects;++o){id r=l.root(o);put(out,r+chain,get(out,r+refs));}return out;
}
inline word scan_digest(const Structural& m){word h=14695981039346656037ull;m.visit([&](id w,Link x){for(id a:{w,x.source.object,x.source.path,x.target.object,x.target.path,x.file})h=(h^a)*1099511628211ull;});return h;}
} // namespace v5abi
