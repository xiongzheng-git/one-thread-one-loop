#include"../source/server.hpp"
void CloseCb(Channel* ch){
    std::cout<<"Close fd:"<<ch->Fd()<<std::endl;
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
    std::cout<<"读"<<"fd"<<fd<<":"<<buf<<std::endl;
    ch->LaunchMonitorWritableEvent();
}
void WriteCb(Channel* ch){
    std::string str ="srv 接收到了数据";
    int ret=send(ch->Fd(),str.c_str(),str.size(),0);
    if(ret<0){
        CloseCb(ch);
    }
    std::cout<<"发送"<<std::endl;
    ch->CloseMonitorWritableEvent();
}
void EventCb(Channel* ch){
    std::cout<<"运行了一个事件"<<std::endl;
}
void ErrorCb(Channel* ch){
    CloseCb(ch);
}
//读到新连接 然后添加到监控
void Acceptor(Channel* channel,Poller* poller){
    int fd=accept(channel->Fd(),nullptr,nullptr);
    if(fd<0){
        ERR_LOG("accept fail");
        return;
    }
    DEBUG_LOG("accept %d",fd);
    Channel* newch=new Channel(fd,poller);
    newch->SetReadableEventCallBack(std::bind(ReadCb,newch));
    newch->SetWritableEventCallBack(std::bind(WriteCb,newch));
    newch->SetEventCallBack(std::bind(EventCb,newch));
    newch->SetCloseEventCallBack(std::bind(CloseCb,newch));
    newch->SetErrorEventCallBack(std::bind(ErrorCb,newch));
    newch->LaunchMonitorReadableEvent();
}
int main(){
    Socket srv;
    srv.CreateServer(8888);
    Poller poller;
    Channel lis_channel(srv.Fd(),&poller);
    lis_channel.SetReadableEventCallBack(std::bind(Acceptor,&lis_channel,&poller));
    lis_channel.LaunchMonitorReadableEvent();
    while(1){
        std::vector<Channel*> actives;
        poller.Poll(actives);
        for(auto act:actives){
            act->Handle();
        }
    }
    srv.Close();
    return 0;
}