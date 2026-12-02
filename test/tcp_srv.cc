#include"../source/server.hpp"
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
    loop->RefreshTimerTask(id);
}
void ErrorCb(Channel* ch){
    CloseCb(ch);
}
//读到新连接，然后添加到监控
void Acceptor(Channel* channel,EventLoop* loop){
    int fd=accept(channel->Fd(),nullptr,nullptr);
    if(fd<0){
        ERR_LOG("accept fail");
        return;
    }
    DEBUG_LOG("accept %d",fd);
    Channel* newch=new Channel(fd,loop);
    uint64_t id= rand();
    newch->SetReadableEventCallBack(std::bind(ReadCb,newch));
    newch->SetWritableEventCallBack(std::bind(WriteCb,newch));
    newch->SetEventCallBack(std::bind(EventCb,newch,loop,id));
    newch->SetCloseEventCallBack(std::bind(CloseCb,newch));
    newch->SetErrorEventCallBack(std::bind(ErrorCb,newch));
    loop->AddTimerTask(id,10,std::bind(CloseCb,newch));
    newch->LaunchMonitorReadableEvent();
}
int main(){
    srand(time(NULL));
    Socket srv;
    srv.CreateServer(8888);
    EventLoop poller;
    Channel lis_channel(srv.Fd(),&poller);
    lis_channel.SetReadableEventCallBack(std::bind(Acceptor,&lis_channel,&poller));
    lis_channel.LaunchMonitorReadableEvent();
    while(1){
        poller.Start();
    }
    srv.Close();
    return 0;
}