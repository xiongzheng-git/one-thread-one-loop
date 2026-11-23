#include<sys/epoll.h>
#include<sys/types.h> 
#include<sys/socket.h>
#include<netinet/in.h>
#include<arpa/inet.h>
#include<unistd.h>
#include<fcntl.h>
#include<cstdint>
#include<cstdlib>
#include<cassert>
#include<algorithm>
#include<vector>
#include<string>
#include<cstring>
#include<unordered_map>
#include<functional>
#include<iostream>

#define MAX_LISTEN 1024
#define Buffer_Default_Size 1024
//###########log###########
#define INF 0
#define DEBUG 1
#define ERR 2
#define DEFAULT_LOG_LEVEL 1
#define LOG(level,format,...)   do{\
    if(level<DEFAULT_LOG_LEVEL) break;\
    time_t t =time(NULL);\
    struct tm* ptm=localtime(&t);\
    char s[32]={0};\
    strftime(s,31,"[%H:%M:%S]",ptm);\
    fprintf(stdout,"%s%s:%d " format "\n",s,__FILE__,__LINE__,##__VA_ARGS__);\
}while(0)
#define INF_LOG(format,...) LOG(INF,format,##__VA_ARGS__)
#define DEBUG_LOG(format,...) LOG(DEBUG,format,##__VA_ARGS__)
#define ERR_LOG(format,...) LOG(ERR,format,##__VA_ARGS__)
//############log############

class Buffer{
private:
    std::vector<char> _buffer;//存放数据的buffer
    uint64_t _writer_idx;//读偏移
    uint64_t _reader_idx;//写偏移
public:
    Buffer():_writer_idx(0),_reader_idx(0),_buffer(Buffer_Default_Size){}
    char* BeginPos(){
        return &*_buffer.begin();
    }
    //获取读位置
    char* ReadPos(){
        return BeginPos()+_reader_idx;
    }
    //获取写位置
    char* WritePos(){
        return BeginPos()+_writer_idx;
    }
    //确保写空间足够
    void EnsureSpaceEnough(uint64_t size){
        if(TailSpaceSize()>size){
            return;
        }
        else if(TailSpaceSize()+HeadSpaceSize()>=size){
            std::copy(ReadPos(),WritePos(),BeginPos());
            _writer_idx=ReadableSize();
            _reader_idx=0;
            return;
        }
        else{//扩容
            _buffer.resize(_writer_idx+size);
        }
    }
    //获取前沿空闲空间大小
    uint64_t TailSpaceSize(){
        return _buffer.size()-_writer_idx;
    }
    //获取后沿空闲空间大小
    uint64_t HeadSpaceSize(){
        return _reader_idx;
    }
    //获取可读数据大小
    uint64_t ReadableSize(){
        return _writer_idx-_reader_idx;
    }
    //移动读偏移
    void MoveReaderIndex(uint64_t size){
        assert(size<=ReadableSize());
        _reader_idx+=size;
    }
    //移动写偏移
    void MoveWriterIndex(uint64_t size){
        assert(size<=TailSpaceSize());
        _writer_idx+=size;
    }
    //读
    void Read(void* buffer,uint64_t size){
        assert(size<=ReadableSize());
        std::copy(ReadPos(),ReadPos()+size,(char*)buffer);
       //std::cout<<(char*)buffer<<std::endl;

    }
    void ReadAndPop(void* buffer,uint64_t size){
        Read(buffer,size);
        MoveReaderIndex(size);
    }
    void ReadAsString(std::string& str,uint64_t size){
        assert(size<=ReadableSize());
        str.resize(size);
        Read(&str[0],size);
        //std::cout<<str<<std::endl;
    }
    void ReadAsStringAndPop(std::string& str,uint64_t size)
    {
        ReadAsString(str,size);
        MoveReaderIndex(size);
    }
    char* FindCRLF(){
        return std::find(ReadPos(),WritePos(),'\n');
    }
    std::string ReadLine(){//读一行数据
        char* pos =FindCRLF();
        if(pos==WritePos()){
            return "";
        }
        std::string str;
        int size =pos-ReadPos();
        // str.resize(size+1);
        // Read(&str[0],size+1);
        ReadAsString(str,size+1);
        return str;
    }
    std::string ReadLineAndPop(){
        std::string str=ReadLine();
        MoveReaderIndex(str.size());
        return str;
    }
    //写
    void Write(const void* buffer,uint64_t size){
        EnsureSpaceEnough(size);
        char* b =(char*) buffer;
        std::copy(b,b+size,WritePos());
    }
    void WriteAndPush(const void* buffer,uint64_t size){
        Write(buffer,size);
        MoveWriterIndex(size);
    }
    void WriteStringToBuffer(const std::string& str){
        Write(str.c_str(),str.size());
    }
    void WriteStringAndPush(const std::string& str){
        WriteStringToBuffer(str);
        MoveWriterIndex(str.size());
    }
    void WriteBufferToBuffer(Buffer& buf){
        Write(buf.ReadPos(),buf.ReadableSize());
    }
    void WriteBufferAndPush(Buffer& buf){
        WriteBufferToBuffer(buf);
        MoveWriterIndex(buf.ReadableSize());
    }
    //清理缓冲区
    void Clear(){
        _writer_idx=0;
        _reader_idx=0;
    }
};

class Socket{
private:
    int _socket_fd;
public:
    Socket():_socket_fd(-1){}
    Socket(int fd):_socket_fd(fd){}
    ~Socket(){Close();}
    int Fd(){return _socket_fd;}
    //创建套接字
    bool Create(){
        _socket_fd= socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        if(_socket_fd<0){
            ERR_LOG("Create socket fail");
            return false;
        } 
        return true;
    }
    //绑定
    bool Bind(const std::string& ip,uint16_t port){
        struct sockaddr_in addr;
        addr.sin_family=AF_INET;
        addr.sin_addr.s_addr=inet_addr(ip.c_str());
        addr.sin_port =htons(port);
        int ret =bind(_socket_fd,(sockaddr*)&addr,sizeof(addr)); 
        if(ret<0){
            ERR_LOG("Bind socket fail");
            return false;
        }
        return true;
    }
    //监听
    bool Listen(int backlog =MAX_LISTEN){
        int ret =listen(_socket_fd,backlog);
        if(ret<0){
            ERR_LOG("Listen socket fail");
            return false;
        }
        return true;
    }
    //发送连接请求
    bool Connect(const std::string& ip,uint16_t port){
        struct sockaddr_in addr;
        addr.sin_family=AF_INET;
        addr.sin_addr.s_addr=inet_addr(ip.c_str());
        addr.sin_port =htons(port);
        int ret =connect(_socket_fd,(sockaddr*)&addr,sizeof(addr)); 
        if(ret<0){
            ERR_LOG("Connect socket fail");
            return false;
        }
        return true;
    }
    //获取连接
    int Accept(){
        int ret =accept(_socket_fd,nullptr,nullptr);
        if(ret<0){
            ERR_LOG("Accept socket fail");
        }
        return ret;
    }
    //发送数据
    ssize_t Send(const void* buf,size_t len,int flags=0){
        ssize_t ret =send(_socket_fd,buf,len,flags);
        if(ret<0){
            ERR_LOG("Send message fail");
            return -1;
        }
        return ret;
    }
    ssize_t NonBlockSend(const void* buf,size_t len){
        return Send(buf,len,MSG_DONTWAIT);
    }
    //接收数据
    ssize_t Recv(void *buf,size_t len,int flags =0){
        ssize_t ret =recv(_socket_fd,buf,len,flags);
        if(ret<=0){
            if(errno==EAGAIN||errno==EINTR){
                return 0;
            }
            ERR_LOG("Recv message fail");
            return -1;
        }
        return ret;
    }
    ssize_t NonBlockRecv(void *buf,size_t len){
        return Recv(buf,len,MSG_DONTWAIT);
    }
    //创建服务器连接
    bool CreateServer(uint16_t port,const std::string& ip="0.0.0.0",int flag=0){
        if(Create()==false) return false;
        if(flag)NonBlock();
        SetReuseAddress();
        if(Bind(ip,port)==false) return false;
        if(Listen()==false) return false;
        return true;
    }
    //创建客户端连接
    bool CreateClient(uint16_t port,const std::string& ip){
        if(Create()==false) return false;
        if(Connect(ip,port)==false) return false;
        return true;
    }
    //设置套接字选项 开启地址端口复用
    void SetReuseAddress(){
        int val=1;
        setsockopt(_socket_fd,SOL_SOCKET,SO_REUSEADDR,&val,sizeof(int));
        val =1;
        setsockopt(_socket_fd,SOL_SOCKET,SO_REUSEPORT,&val,sizeof(int));
    }
    //设置套接字非阻塞
    void NonBlock(){
        int flag=fcntl(_socket_fd,F_GETFL);
        fcntl(_socket_fd,F_SETFL,flag|O_NONBLOCK);
    }
    //关闭套接字
    void Close(){
        if(_socket_fd!=-1)
        {
            close(_socket_fd);
            _socket_fd=-1;            
        }
    }  
};
class Poller;
//IO事件的管理和监控
class Channel{
private:
    int _fd;
    Poller* _poller;
    uint32_t _event;
    uint32_t _revent;
    using EventCallBack =std::function<void(/**/)>;
    EventCallBack _read_cb;
    EventCallBack _write_cb;
    EventCallBack _event_cb;
    EventCallBack _close_cb;
    EventCallBack _error_cb;

public:
    Channel(int fd,Poller* poller):_fd(fd),_poller(poller),_event(0),_revent(0){}
    //获得fd
    int Fd(){return _fd;};
    //获得想要监控的事件
    uint32_t Event(){return _event;};
    //设置就绪事件
    void SetReadyEvent(uint32_t event){_revent =event;}
    void Update();
    //启动监控可读事件
    void LaunchMonitorReadableEvent(){
        _event|=EPOLLIN;
        Update();
    }
    //启动监控可写事件
    void LaunchMonitorWritableEvent(){
        _event|=EPOLLOUT;
         Update();
    }
    //关闭监控可读事件
    void CloseMonitorReadableEvent(){
        _event&=~EPOLLIN;
         Update();
    }
    //关闭监控可写事件
    void CloseMonitorWritableEvent(){
        _event&=~EPOLLOUT;
         Update();
    }
    //关闭监控所有事件
    void CloseMonitorEvent(){
        _event=0;
         Update();
    }
    //关闭监控
    void CloseMonitor();
    //是否监控可读事件
    bool MonitorReadableEvent(){
        return _event&EPOLLIN;
    }
    //是否监控可写事件
    bool MonitorWritableEvent(){
        return _event&EPOLLOUT;
    }
    //设置读事件回调
    void SetReadableEventCallBack(const EventCallBack& cb){_read_cb=cb;}
    //设置写事件回调
    void SetWritableEventCallBack(const EventCallBack& cb){_write_cb=cb;}
    //设置任意事件回调
    void SetEventCallBack(const EventCallBack& cb){_event_cb=cb;}
    //设置连接断开事件回调
    void SetCloseEventCallBack(const EventCallBack& cb){_close_cb=cb;}
    //设置错误事件回调
    void SetErrorEventCallBack(const EventCallBack& cb){_error_cb=cb;}

    //对事件就绪进行处理
    void Handle(){
        if((_revent&EPOLLIN)||(_revent&EPOLLRDHUP)||(_revent&EPOLLPRI)){
            if(_event_cb) _event_cb();
            if(_read_cb) _read_cb();
        }
        if(_revent&EPOLLOUT){
            if(_event_cb) _event_cb();
            if(_write_cb) _write_cb();
        }
        if(_revent&EPOLLHUP){
            if(_event_cb) _event_cb();
            if(_close_cb) _close_cb();}
        if(_revent&EPOLLERR){
            if(_event_cb) _event_cb();
            if(_error_cb) _error_cb();}

    }
};
//描述符事件的监控
#define MAX_EPOLLEVENT 1024
class Poller{
private:
    int _epfd;
    struct epoll_event _events[MAX_EPOLLEVENT];
    std::unordered_map<int,Channel*> _fd_map_channel;
    void update(Channel* channel,int op){
        //int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event);
        int fd=channel->Fd();
        struct epoll_event event;
        event.events=channel->Event();
        event.data.fd=fd;
        int ret=epoll_ctl(_epfd,op,fd,&event);
        if(ret<0){
            ERR_LOG("EPOLL CTL FAIL");
            return;
        }
        return;
    }
    bool HasChannel(Channel* Channel){
        auto it =_fd_map_channel.find(Channel->Fd());
        if(it==_fd_map_channel.end()){
            return false;
        }
        return true;
    }
public:
    Poller(){
        _epfd=epoll_create(MAX_EPOLLEVENT);
        if(_epfd<0){
            ERR_LOG("EPOLL CREATE FAIL");
            abort();
        }
    }
    ~Poller(){
        std::cout<<"~Poller()"<<std::endl;
        if(_epfd>=0) close(_epfd);
    }
    //对监控事件的添加和修改
    void UpdateEvent(Channel* channel){
        if(HasChannel(channel)){//修改
            update(channel,EPOLL_CTL_MOD);
        }
        else{//添加
            // _fd_map_channel[channel->Fd()] =channel;
            //DEBUG_LOG("add %d",channel->Fd());
            update(channel,EPOLL_CTL_ADD);
            _fd_map_channel.insert({channel->Fd(),channel});
            // for(auto e:_fd_map_channel){
            //     std::cout<<e.second->Fd()<<" ";
            // }
            // std::cout<<std::endl;
        }
    }
    //对监控事件的删除
    void Delete(Channel* channel){
         auto it =_fd_map_channel.find(channel->Fd());
        if(it==_fd_map_channel.end()){
            return;
        }
        //DEBUG_LOG("delete %d",channel->Fd());
        update(channel,EPOLL_CTL_DEL);
        _fd_map_channel.erase(channel->Fd());
    }
    //监控
    void Poll(std::vector<Channel*>& actives){

        //  int epoll_wait(int epfd, struct epoll_event *events,int maxevents, int timeout);
        int nfds=epoll_wait(_epfd,_events,MAX_EPOLLEVENT,-1);
        if(nfds<0){
            if(errno ==EINTR) return;
            ERR_LOG("EPOLL WAIT FAIL,%s",strerror(errno));
            abort();
        }
        for(int i=0;i<nfds;i++){
            int fd=_events[i].data.fd;
            //DEBUG_LOG("poll %d",fd);
            // for(auto e:_fd_map_channel){
            //     std::cout<<e.second->Fd()<<" ";
            // }
            // std::cout<<std::endl;
            auto it =_fd_map_channel.find(fd);
            assert(it!=_fd_map_channel.end());
            Channel* channel=it->second;
            channel->SetReadyEvent(_events[i].events);
            actives.push_back(channel);
        }
        return;
    }
};

void Channel::CloseMonitor(){_poller->Delete(this);}
void Channel::Update(){_poller->UpdateEvent(this);}
