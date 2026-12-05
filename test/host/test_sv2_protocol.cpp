#include "core/sv2_protocol.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using sv2::Frame; using sv2::Event;
static void u(std::vector<uint8_t> &v, uint32_t x, int size = 4) { while (size--) { v.push_back(x); x >>= 8; } }
static Frame success(uint32_t flags=0) { Frame f(0,1);u(f.payload,2,2);u(f.payload,flags);return f; }
static Frame channel() {
    Frame f(0, 0x14); auto &v = f.payload; u(v,1); u(v,7); v.insert(v.end(),32,255);
    u(v,8,2); v.push_back(2); v.push_back(0xaa); v.push_back(0xbb); u(v,11); return f;
}
static Frame job(uint32_t id, bool future, uint32_t time = 1800000000, bool rolling = false) {
    Frame f(0x8000, 0x1f); auto &v=f.payload; u(v,11); u(v,id); v.push_back(!future);
    if (!future) u(v,time);
    u(v,0x20000000); v.push_back(rolling); v.push_back(1); v.insert(v.end(),32,0x11);
    u(v,2,2); v.push_back(1); v.push_back(2); u(v,1,2); v.push_back(3); return f;
}
static Frame previous(uint32_t id) {
    Frame f(0x8000,0x20); auto &v=f.payload; u(v,11); u(v,id); v.insert(v.end(),32,0x22);
    u(v,1800000000); u(v,0x1d00ffff); return f;
}
static Frame ack(uint32_t last, uint32_t count) {
    Frame f(0x8000,0x1c); auto &v=f.payload; u(v,7);u(v,last);u(v,count);u(v,0);u(v,0);return f;
}
static stratum::Share share(const work::Work &w, uint32_t nonce=123) {
    stratum::Share s{}; strcpy(s.jobId,w.jobId.c_str());strcpy(s.extranonce2,w.extranonce2Hex.c_str());
    s.ntime=w.ntime;s.nonce=nonce;s.version=0x20000000;
    assert(sha::scan(w.mid,nonce,UINT32_MAX,s.hash)); s.difficulty=work::hashDifficulty(s.hash); return s;
}
int main(int argc, char **) {
    sv2::Protocol p;
    auto setup = p.setup("p",3333,"a","v");
    const uint8_t expected[] = {0,2,0,2,0,0,0,0,0,1,'p',5,13,1,'a',5,'E','S','P','3','2',1,'v',0};
    assert(setup.type==0 && setup.payload==std::vector<uint8_t>(expected,expected+sizeof(expected)));
    assert(p.handle(success())==Event::Setup);
    auto open=p.open("address.worker",1000000);
    assert(open.type==0x13 && open.payload[4]==14 && open.payload[open.payload.size()-2]==8);
    assert(p.handle(channel())==Event::Opened && p.opened());
    assert(p.handle(job(42,true))==Event::None && !p.hasJob());
    for (uint32_t bits : {0u, 0x1d80ffffu, 0x23000001u}) {
        auto invalid = p; auto frame = previous(42);
        for (int i = 0; i < 4; ++i) frame.payload[frame.payload.size()-4+i] = bits >> (8*i);
        assert(invalid.handle(frame) == Event::Error && !invalid.hasJob());
    }
    assert(p.handle(previous(42))==Event::Job && p.job().clean);
    work::Work w;work::build(p.job(),10,w);
    assert(w.extranonce2Hex=="000000000000000a" && w.exactShareTarget && w.quickLimit==UINT32_MAX);
    // Python independently verifies this header's coinbase, merkle root and hash.
    if(argc>1){ auto s=share(w);auto submitted=p.submit(s);
        printf("%s\n%s\n",work::toHex(w.header,80).c_str(),work::toHex(submitted.payload.data(),submitted.payload.size()).c_str());return 0;}
    auto s=share(w);assert(!p.submit(s).payload.empty());assert(!p.submit(s).payload.empty());assert(!p.submit(s).payload.empty());
    assert(p.pending()==3);
    Frame rejected(0x8000,0x1d);u(rejected.payload,7);u(rejected.payload,1);rejected.payload.push_back(3);
    rejected.payload.insert(rejected.payload.end(),{'b','a','d'});
    assert(p.handle(rejected)==Event::Rejected && p.acknowledged()==1 && p.pending()==2);
    assert(p.acknowledgment(0).id==1 && p.acknowledgment(0).difficulty==w.shareDifficulty);
    assert(p.handle(rejected)==Event::None && p.acknowledged()==0);
    auto invalid=p;
    assert(invalid.handle(ack(2,3))==Event::Error && invalid.pending()==2);
    assert(p.handle(ack(2,2))==Event::Accepted && p.acknowledged()==2 && p.pending()==0);
    assert(p.acknowledgment(0).id==0 && p.acknowledgment(1).id==2);
    assert(p.acknowledgment(0).difficulty==w.shareDifficulty && p.acknowledgment(1).difficulty==w.shareDifficulty);
    assert(p.handle(ack(2,2))==Event::None && p.acknowledged()==0);
    {   // A batch may cover shares submitted under different dynamic targets.
        sv2::Protocol credits;
        assert(credits.handle(success())==Event::Setup && credits.handle(channel())==Event::Opened);
        assert(credits.handle(job(1,true))==Event::None && credits.handle(previous(1))==Event::Job);
        work::Work original;work::build(credits.job(),1,original);
        auto candidate=share(original);memset(candidate.hash,0,32);
        double first=credits.job().difficulty;
        assert(!credits.submit(candidate).payload.empty() && credits.submissionId()==0);
        Frame changed(0x8000,0x21);u(changed.payload,7);changed.payload.resize(36,255);changed.payload[35]=0x7f;
        assert(credits.handle(changed)==Event::Target);
        double second=credits.job().difficulty;assert(second>first);
        assert(!credits.submit(candidate).payload.empty() && credits.submissionId()==1);
        changed.payload[35]=0x3f;assert(credits.handle(changed)==Event::Target);
        assert(credits.handle(ack(1,2))==Event::Accepted && credits.acknowledged()==2);
        assert(credits.acknowledgment(0).id==0 && credits.acknowledgment(0).difficulty==first);
        assert(credits.acknowledgment(1).id==1 && credits.acknowledgment(1).difficulty==second);
    }
    assert(p.handle(job(43,false,1800000001))==Event::Job && !p.job().clean);
    {   // A future job announced early survives many template updates before its block.
        auto early=p;
        assert(early.handle(job(500,true))==Event::None);
        for(uint32_t i=0;i<20;++i)assert(early.handle(job(600+i,false,1800000002+i))==Event::Job);
        assert(early.handle(previous(500))==Event::Job && early.job().id=="500" && early.job().clean);
        // Two future jobs and a stream of updates: both kept, either can be chosen.
        auto two=p;
        assert(two.handle(job(700,true))==Event::None && two.handle(job(701,true))==Event::None);
        for(uint32_t i=0;i<20;++i)assert(two.handle(job(800+i,false,1800000002+i))==Event::Job);
        assert(two.handle(previous(701))==Event::Job && two.job().id=="701");
    }
    auto bounded=p;
    for(int i=0;i<32;++i)assert(!bounded.submit(s).payload.empty());
    assert(bounded.pending()==32 && bounded.submit(s).payload.empty());
    assert(bounded.handle(ack(34,32))==Event::Accepted && bounded.acknowledged()==32 && bounded.pending()==0);
    assert(!p.submit(s).payload.empty()); // previous job remains valid on the same previous block
    Frame target(0x8000,0x21);u(target.payload,7);target.payload.resize(36,0);target.payload[4]=1;
    assert(p.handle(target)==Event::Target && p.job().exactShareTarget);
    assert(p.submit(s).payload.empty()); // recheck exact U256 after a target change

    // Jobs received with an explicit ntime keep their original target. Future
    // jobs, including one activated by SetNewPrevHash, follow SetTarget.
    sv2::Protocol targets; assert(targets.handle(success())==Event::Setup); assert(targets.handle(channel())==Event::Opened);
    assert(targets.handle(job(1,true))==Event::None); assert(targets.handle(previous(1))==Event::Job);
    work::Work future; work::build(targets.job(),1,future); auto futureShare=share(future);
    assert(targets.handle(job(2,false))==Event::Job);
    work::Work fixed; work::build(targets.job(),2,fixed); auto fixedShare=share(fixed);
    assert(targets.handle(target)==Event::Target);
    assert(targets.job().difficulty==fixed.shareDifficulty);
    work::Work unchanged; work::build(targets.job(),2,unchanged);
    assert(!memcmp(unchanged.shareTarget,fixed.shareTarget,32));
    assert(!targets.submit(fixedShare).payload.empty());
    assert(targets.submit(futureShare).payload.empty());
    assert(targets.handle(job(3,false))==Event::Job); work::Work harder; work::build(targets.job(),3,harder);
    assert(!memcmp(harder.shareTarget,target.payload.data()+4,32));
    // A pending future job adopts the newest target before activation, and
    // keeps following target updates when it becomes the active work.
    assert(targets.handle(job(4,true))==Event::None);
    Frame easier=target; for(size_t i=4;i<36;++i)easier.payload[i]=255;
    assert(targets.handle(easier)==Event::Target);
    assert(targets.handle(previous(4))==Event::Job && targets.job().shareTarget[31]==255);
    assert(targets.submit(fixedShare).payload.empty()); // previous-block work invalidated
    assert(targets.handle(target)==Event::Target && targets.job().shareTarget[31]==0);
    work::Work active;work::build(targets.job(),4,active);
    assert(!memcmp(active.shareTarget,target.payload.data()+4,32));
    for (const auto &frame : {success(),channel(),job(42,true),previous(42),ack(2,2),target,rejected}) {
        for(size_t n=0;n<frame.payload.size();++n){
            sv2::Protocol parser;
            assert(parser.handle(success())==Event::Setup);assert(parser.handle(channel())==Event::Opened);
            Frame cut=frame;cut.payload.resize(n);assert(parser.handle(cut)==Event::Error);
        }
    }
    sv2::Protocol cache;assert(cache.handle(success())==Event::Setup);assert(cache.handle(channel())==Event::Opened);
    assert(cache.handle(previous(999))==Event::Error);
    auto malformed=job(44,true);malformed.payload[8]=2;assert(cache.handle(malformed)==Event::Error);
    Frame foreign=job(44,true);foreign.payload[0]=99;assert(cache.handle(foreign)==Event::Error);
    assert(cache.handle(job(44,true))==Event::None);assert(cache.handle(job(44,true))==Event::Error);
    sv2::Protocol changes;assert(changes.handle(success())==Event::Setup);assert(changes.handle(channel())==Event::Opened);
    assert(changes.handle(job(1,true))==Event::None);
    Frame prefix(0x8000,0x19);u(prefix.payload,7);prefix.payload.insert(prefix.payload.end(),{2,0xcc,0xdd});
    assert(changes.handle(prefix)==Event::None && !changes.hasJob());
    assert(changes.handle(previous(1))==Event::Job);
    assert(changes.job().extranonce1==std::vector<uint8_t>({0xaa,0xbb})); // old future job keeps its own prefix
    work::Work oldPrefix;work::build(changes.job(),11,oldPrefix);auto oldShare=share(oldPrefix);
    assert(changes.handle(job(2,false))==Event::Job);
    assert(changes.job().extranonce1==std::vector<uint8_t>({0xcc,0xdd}));
    assert(!changes.submit(oldShare).payload.empty()); // prefix change did not invalidate the old job
    auto groupPrefix=prefix;groupPrefix.payload[0]=11;groupPrefix.payload[5]=0xee;
    assert(changes.handle(groupPrefix)==Event::None);
    assert(changes.handle(job(3,false))==Event::Job && changes.job().extranonce1[0]==0xcc);
    Frame regroup(0,0x25);u(regroup.payload,12);u(regroup.payload,1,2);u(regroup.payload,7);
    assert(changes.handle(regroup)==Event::None);
    auto groupedJob=job(4,false);groupedJob.payload[0]=12;
    assert(changes.handle(groupedJob)==Event::Job && changes.job().id=="4");
    Frame close(0x8000,0x18);u(close.payload,99);close.payload.push_back(0);
    assert(changes.handle(close)==Event::None && changes.opened());
    close.payload[0]=12;assert(changes.handle(close)==Event::Error); // our group was closed
    for(const auto &frame:{prefix,regroup,close})for(size_t n=0;n<frame.payload.size();++n){
        sv2::Protocol parser;assert(parser.handle(success())==Event::Setup);assert(parser.handle(channel())==Event::Opened);
        Frame cut=frame;cut.payload.resize(n);assert(parser.handle(cut)==Event::Error);
    }
    sv2::Protocol roll; assert(roll.handle(success())==Event::Setup);assert(roll.handle(channel())==Event::Opened);
    assert(roll.handle(job(1,true,1800000000,true))==Event::None);
    assert(roll.handle(previous(1))==Event::Job&&roll.job().versionMask==0x1fffe000);
    work::Work rw;work::build(roll.job(),1,rw);auto rs=share(rw);
    rs.version=0x20002000;memcpy(rw.header,&rs.version,4);memcpy(rw.header+76,&rs.nonce,4);
    sha::sha256d(rw.header,80,rs.hash);assert(!roll.submit(rs).payload.empty());
    rs.version^=1;assert(roll.submit(rs).payload.empty()); // outside negotiated BIP320 mask
    rs.version=0x20002000;assert(p.submit(rs).payload.empty()); // other job: no rolling permission
    // Setup request and success flags have different bit assignments. ASICs
    // require request bit 2; success bit 1 (extended channels) is compatible,
    // whereas success bit 0 (fixed version) cannot satisfy that requirement.
    for(uint32_t flags:{0u,2u}) {
        sv2::Protocol required;
        auto request=required.setup("p",23330,"a","v",true);
        assert(request.payload[5]==4 && request.payload[6]==0 && request.payload[7]==0 && request.payload[8]==0);
        assert(required.handle(success(flags))==Event::Setup && required.handle(channel())==Event::Opened);
        assert(required.handle(job(1,true,1800000000,true))==Event::None);
        assert(required.handle(previous(1))==Event::Job && required.job().versionMask==0x1fffe000);
        for(bool future:{false,true}) {
            auto invalid=required;
            assert(invalid.handle(job(2,future,1800000001,false))==Event::Error);
            assert(invalid.versionRollingRefused() && invalid.job().id=="1"); // no invalid work published/cached
        }
    }
    for(uint32_t flags:{1u,3u}) {
        sv2::Protocol required;required.setup("p",23330,"a","v",true);
        assert(required.handle(success(flags))==Event::Error && required.versionRollingRefused());
    }
    {
        sv2::Protocol required;required.setup("p",23330,"a","v",true);
        Frame refused(0,2);u(refused.payload,4);refused.payload.push_back(0);
        assert(required.handle(refused)==Event::Error && required.versionRollingRefused());
        sv2::Protocol wrong;wrong.setup("p",23330,"a","v",true);
        assert(wrong.handle(success(4))==Event::Error); // request bit 2 is not a valid success flag
    }
    {
        sv2::Protocol fixed;
        auto request=fixed.setup("p",23330,"a","v",false);
        assert(request.payload[5]==0 && fixed.handle(success(1))==Event::Setup);
        assert(fixed.handle(channel())==Event::Opened && fixed.handle(job(1,true))==Event::None);
        assert(fixed.handle(previous(1))==Event::Job && fixed.job().versionMask==0);
        assert(fixed.handle(job(2,true,1800000000,true))==Event::Error); // honor server's fixed-version constraint
    }
    auto largeJob = [](uint32_t id, size_t coinb2Len) {
        Frame f(0x8000, 0x1f); auto &v = f.payload;
        u(v, 11); u(v, id); v.push_back(0);
        u(v, 0x20000000); v.push_back(0); v.push_back(0);
        u(v, 4, 2); v.insert(v.end(), {1, 0, 0, 0});
        u(v, uint32_t(coinb2Len), 2); v.insert(v.end(), coinb2Len, 0xab);
        return f;
    };
    {
        sv2::Protocol stdProto;
        assert(stdProto.maxPayload() == sv2::kMaxPayload && stdProto.maxJobMemory() == sv2::kMaxJobMemory);
        assert(stdProto.handle(success()) == Event::Setup && stdProto.handle(channel()) == Event::Opened);
        assert(stdProto.handle(largeJob(1, 17000)) == Event::Error);

        sv2::Protocol stdCum;
        assert(stdCum.handle(success()) == Event::Setup && stdCum.handle(channel()) == Event::Opened);
        assert(stdCum.handle(largeJob(1, 16000)) == Event::None);
        assert(stdCum.handle(largeJob(2, 16000)) == Event::None);
        assert(stdCum.handle(largeJob(3, 1000)) == Event::Error);

        sv2::Protocol psram(true);
        assert(psram.maxPayload() == sv2::kPsramMaxPayload && psram.maxJobMemory() == sv2::kPsramMaxJobMemory);
        assert(psram.handle(success()) == Event::Setup && psram.handle(channel()) == Event::Opened);
        assert(psram.handle(largeJob(10, 35000)) == Event::None);
        assert(psram.handle(largeJob(11, 65000)) == Event::None);
        assert(psram.handle(previous(11)) == Event::Job && psram.job().coinb2.size() == 65000);
        work::Work lw; work::build(psram.job(), 1, lw);
        assert(!psram.submit(share(lw)).payload.empty());

        sv2::Protocol bounded(true);
        assert(bounded.handle(success()) == Event::Setup && bounded.handle(channel()) == Event::Opened);
        for (uint32_t id = 0; id < 4; ++id) assert(bounded.handle(largeJob(id, 65000)) == Event::None);
        assert(bounded.handle(largeJob(5, 3000)) == Event::Error);

        // SV2 spec 3.4.1: unknown extension types (non-zero lower 15 bits) are ignored.
        assert(psram.handle(Frame(0x4c54, 0x01, std::vector<uint8_t>(16, 0))) == Event::None);
        assert(psram.handle(Frame(0x8000 | 0x5052, 0x02, std::vector<uint8_t>(200000, 0))) == Event::None);
        assert(psram.opened() && psram.hasJob());
    }
    puts("SV2 protocol: exact wire layout, extended jobs, unique extranonces, clean/non-clean jobs, exact targets, batched acknowledgments, duplicate rejection, PSRAM limits and all truncated frames passed");
}
