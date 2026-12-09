#include"../source/server.hpp"
uint64_t id= 0;
EventLoop baseloop;
// std::vector<LoopThread> loop(2);
// int conn_id=0;
LoopThreadPool pool(&baseloop);
void CloseCb(Channel* ch){
    // std::cout<<"Close fd:"<<ch->Fd()<<std::endl;
    DEBUG_LOG("Close fd:%d",ch->Fd());
    ch->CloseMonitor();
    if(ch) delete ch;
}
void ReadCb(Channel* ch){
    int fd =ch->Fd();
    char buf[1024]={0};
    int ret=recv(fd,buf,1023,0);
    if(ret<=0){
        CloseCb(ch);
        return;
    }
    // std::cout<<"读"<<"fd"<<fd<<":"<<buf<<std::endl;
    DEBUG_LOG("%s",buf);
    ch->LaunchMonitorWritableEvent();
}
void WriteCb(Channel* ch){
    std::string str ="srv 接收到了数据";
    int ret=send(ch->Fd(),str.c_str(),str.size(),0);
    if(ret<0){
        CloseCb(ch);
        return;
    }
    // std::cout<<"发送"<<std::endl;
    ch->CloseMonitorWritableEvent();
}
void EventCb(Channel* ch,EventLoop* loop,uint64_t id){
    if(loop->HasInTimerWheel(id))
        loop->RefreshTimerTask(id);
}
void ErrorCb(Channel* ch){
    CloseCb(ch);
}

std::unordered_map<uint64_t,PtrConnection> conns;

void OnConnected(const PtrConnection& conn){
    DEBUG_LOG("connected ptr:%p",&conn);
}
void OnMessage(const PtrConnection& conn,Buffer* buf){
    std::string str1;
    buf->ReadAsStringAndPop(str1,buf->ReadableSize());
    DEBUG_LOG("read:%s",str1.c_str());
    std::string str2="ni hao";
    conn->Send(str2.c_str(),str2.size());
    conn->ShutDown();
}
void OnSrvClosed(const PtrConnection& conn){
    conns.erase(conn->Id());
}
// //读到新连接，然后添加到监控
// void Acceptor(Channel* channel,EventLoop* loop){
//     int fd=accept(channel->Fd(),nullptr,nullptr);
//     if(fd<0){
//         ERR_LOG("accept fail");
//         return;
//     }
//     DEBUG_LOG("accept %d",fd);
//     // Channel* newch=new Channel(fd,loop);
//     PtrConnection conn(new Connection(id,loop,fd));
//     id++;
//     // uint64_t id= rand();
    // // newch->SetReadableEventCallBack(std::bind(ReadCb,newch));
//     // newch->SetWritableEventCallBack(std::bind(WriteCb,newch));
//     // newch->SetEventCallBack(std::bind(EventCb,newch,loop,id));
//     // newch->SetCloseEventCallBack(std::bind(CloseCb,newch));
//     // newch->SetErrorEventCallBack(std::bind(ErrorCb,newch));
//     conn->SetConnectedCallBack(OnConnected);
//     conn->SetMessageCallBack(OnMessage);
//     conn->SetSrvClosedCallBack(OnSrvClosed);
//     // loop->AddTimerTask(id,10,std::bind(CloseCb,newch));
//     // newch->LaunchMonitorReadableEvent();
//     conn->EnableInactiveDestroy(10);
//     conn->Establish();
//     conns.insert({conn->Id(),conn});

// }
void HandleAccept(int fd){
    // conn_id=(conn_id+1)%2;
    DEBUG_LOG("accept %d",fd);
    // Channel* newch=new Channel(fd,loop);
    PtrConnection conn(new Connection(id,pool.Allocate(),fd));
    id++;
    // uint64_t id= rand();
    // newch->SetReadableEventCallBack(std::bind(ReadCb,newch));
    // newch->SetWritableEventCallBack(std::bind(WriteCb,newch));
    // newch->SetEventCallBack(std::bind(EventCb,newch,loop,id));
    // newch->SetCloseEventCallBack(std::bind(CloseCb,newch));
    // newch->SetErrorEventCallBack(std::bind(ErrorCb,newch));
    conn->SetConnectedCallBack(OnConnected);
    conn->SetMessageCallBack(OnMessage);
    conn->SetSrvClosedCallBack(OnSrvClosed);
    // loop->AddTimerTask(id,10,std::bind(CloseCb,newch));
    // newch->LaunchMonitorReadableEvent();
    conn->EnableInactiveDestroy(10);
    conn->Establish();
    conns.insert({conn->Id(),conn});
}
int main(){
    pool.SetThreadCount(2);
    pool.Create();
    // srand(time(NULL));
    // Socket srv;
    // srv.CreateServer(8888);
    Acceptor acc(&baseloop,8888);
    acc.SetAcceptCallBack(HandleAccept);
    acc.Listen();
    
    // Channel lis_channel(srv.Fd(),&poller);
    // lis_channel.SetReadableEventCallBack(std::bind(Acceptor,&lis_channel,&poller));
    // lis_channel.LaunchMonitorReadableEvent();
    // while(1){
    //     baseloop.Start();
    // }
    baseloop.Start();

    //srv.Close();
    return 0;
}