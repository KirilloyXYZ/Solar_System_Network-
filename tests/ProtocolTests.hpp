#pragma once
#include "../network/Protocol.hpp"
inline void TestProtocol()
{
    using namespace solar;
    Check(Crc32c("123456789")==0xe3069283,"CRC32C");
    Check(Sha256("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA");
    auto n=std::make_unique<Network>();
    auto a=n->Add("A",{3}),b=n->Add("B",{4});
    auto& x=n->Get(a); auto& y=n->Get(b);
    Protocol p;
    std::string bytes(BlockSize+9,'\0'); bytes.back()='X';
    Request r; r.worker=b; r.client=a; r.expires=Day; r.science=Kind::Fetch;
    r.file=p.Import(y,"a file",bytes);
    r.id=p.Submit(*n,r,0);
    auto command=x.queue.Get(0); x.queue.Clear();
    p.Receive(y,command,2); p.Receive(y,command,3);
    Check(y.queue.GetLength()==1,"Duplicate command");
    y.queue.Clear(); p.Execute(*n,y,r,4);
    for(int i:{0,2,2,1}) p.Receive(x,y.queue.Get(i),6);
    Check(x.Find(r.file) && x.Find(r.file)->bytes==bytes && x.files.GetLength()==1,"Reassembly");
    x.queue.Clear(); y.queue.Clear(); p.Maintain(*n,15000);
    p.Receive(x,y.queue.Get(0),15100);
    p.Receive(y,x.queue.Get(0),15200);
    Check(y.sent.Get(0).confirmed && p.metrics.retries==1,"Lost ACK");
}
