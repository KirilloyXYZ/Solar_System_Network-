#pragma once
#include "NetworkFixture.hpp"
#include "../network/Protocol.hpp"
inline void TestProtocol()
{
    using namespace solar;
    Check(Crc32c("123456789")==0xe3069283,"CRC32C");
    Check(Sha256("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA");
    auto n=std::make_unique<Network>();
    auto a=n->Add("A",{3}),b=n->Add("B",{4});
    auto& x=NetworkFixture::StationAt(*n,a); auto& y=NetworkFixture::StationAt(*n,b);
    Protocol p;
    std::string bytes(BlockSize+9,'\0'); bytes.back()='X';
    Request r; r.worker=b; r.client=a; r.expires=Day; r.science=Kind::Fetch;
    r.file=p.Import(y,"a file",bytes);
    r.id=p.Submit(*n,r,0);
    auto command=x.queue.Get(0); x.queue.Clear();
    p.Receive(y,command,2); p.Receive(y,command,3);
    Check(y.queue.GetLength()==1,"Duplicate command");
    y.queue.Clear(); p.Execute(*n,y,r,4);
    p.OnStarted(y,y.queue.Get(0),4);
    p.Maintain(*n,4);
    for(int i:{0,2,2,1}) p.Receive(x,y.queue.Get(i),6);
    Check(x.Find(r.file) && x.Find(r.file)->bytes==bytes && x.files.GetLength()==1,"Reassembly");
    Check(x.inbox.Get(0).accepted == bytes.size() && !std::isfinite(p.Lookup(r.id).confirmed),
          "Duplicate blocks and delivery without ACK");
    x.queue.Clear(); y.queue.Clear(); p.Maintain(*n,15000);
    p.OnStarted(y,y.queue.Get(0),15000);
    p.Receive(x,y.queue.Get(0),15100);
    p.Receive(y,x.queue.Get(0),15200);
    Check(y.sent.Get(0).confirmed && p.Lookup(r.id).confirmed == 15200 && p.metrics.retries == 1, "Lost ACK");

    auto encoded=command;
    encoded.visited.Append(17);
    encoded.bytes=std::string("a\0b",3);
    auto wire=Encode(encoded);
    auto decoded=Decode(wire);
    Check(wire.size()==encoded.Size() && decoded && decoded->bytes==encoded.bytes &&
          decoded->request.id==r.id && decoded->visited.Get(0)==17 && Encode(*decoded)==wire,"Wire round trip");
    for (std::size_t n=0;n<wire.size();++n)
        Check(!Decode(std::string_view(wire).substr(0,n)),"Truncated frame");
    wire.back()^=1;
    Check(!Decode(wire),"Damaged checksum trailer");
    p.Maintain(*n,Day);
    Check(!y.sent.GetLength() && !y.commands.GetLength() && !x.inbox.GetLength(),"Protocol TTL");
}
