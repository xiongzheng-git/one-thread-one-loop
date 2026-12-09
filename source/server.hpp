#include<sys/epoll.h>
#include<sys/types.h> 
#include<sys/socket.h>
#include<sys/eventfd.h>
#include<sys/timerfd.h>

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
#include<thread>
#include<mutex>
#include<condition_variable>
#include<memory>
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
    fprintf(stdout,"%p %s%s:%d " format "\n",(void*)pthread_self(),s,__FILE__,__LINE__,##__VA_ARGS__);\
}while(0)
#define INF_LOG(format,...) LOG(INF,format,##__VA_ARGS__)
#define DEBUG_LOG(format,...) LOG(DEBUG,format,##__VA_ARGS__)
#define ERR_LOG(format,...) LOG(ERR,format,##__VA_ARGS__)
//############log############
class Any{
public:
    Any():_content(nullptr){}
    template<class T>
    Any(const T&val):_content(new holder<T>(val)){}
    
    // any(const any& val):_content(val._content){}
    Any(const Any& val):_content(val._content?val._content->clone():nullptr){}
    void swap(Any&val){
        std::swap(_content,val._content);
    }
    template<class T>
    Any& operator=(const T&val){
        _content=new holder<T>(val);
        return *this;
    }
    Any& operator=(Any&val){
        this->swap(val);
        return *this;
    }
    const std::type_info& type(){
        return _content?_content->type():typeid(void);
    }
    template<class T>
    T* get(){
        assert(type()==typeid(T));
        return &((holder<T>*)_content)->_val;
    }
    ~Any(){
        delete _content;
    }
private:
    class placeholder{
    public:
        //placeholder();
        virtual ~placeholder()=default;
        virtual placeholder* clone()=0;
        virtual  const std::type_info& type()=0;

    }; 
    template<class T>
    class holder: public placeholder{
    public:
        holder(const T&val):_val(val){}
        ~holder(){}
        holder* clone(){
            return new holder<T>(_val);
        }
         const std::type_info& type(){
            return typeid(T);
        }
        T _val;
    };
   
    placeholder* _content;
};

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
        if(size==0) return;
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
    int ReleaseFd(){
        int fd=_socket_fd;
        _socket_fd=-1;
        return fd;
    }
    //发送数据
    ssize_t Send(const void* buf,size_t len,int flags=0){
        if(len==0) return 0;
        ssize_t ret =send(_socket_fd,buf,len,flags);
        if(ret<0){
            if(errno==EAGAIN||errno==EINTR) return 0;
            ERR_LOG("Send message fail");
            return -1;
        }
        return ret;
    }
    ssize_t NonBlockSend(const void* buf,size_t len){
        if(len==0) return 0;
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
class EventLoop;
//IO事件的管理和监控
class Channel{
private:
    int _fd;
    EventLoop* _poller;
    uint32_t _event;
    uint32_t _revent;
    using EventCallBack =std::function<void(/**/)>;
    EventCallBack _read_cb;
    EventCallBack _write_cb;
    EventCallBack _event_cb;
    EventCallBack _close_cb;
    EventCallBack _error_cb;

public:
    Channel(int fd,EventLoop* poller):_fd(fd),_poller(poller),_event(0),_revent(0){}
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
            if(_read_cb) _read_cb();
            if(_event_cb) _event_cb();
        }
        if(_revent&EPOLLOUT){
            if(_write_cb) _write_cb();
            if(_event_cb) _event_cb();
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
    void DeleteEvent(Channel* channel){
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

using TaskFunc =std::function<void()>;
using ReleaseFuc =std::function<void()>;
class TimerTask{
    uint64_t _id;//任务唯一标识
    uint32_t _timeout;//超时时间
    TaskFunc _cb;//任务回调函数
    ReleaseFuc _release_cb;
    bool _cancel;
public:
    TimerTask(uint64_t id,uint32_t timeout,const TaskFunc& cb)
    :_id(id),_timeout(timeout),_cb(cb),_cancel(false){}
    ~TimerTask(){
        if(!_cancel)_cb();
        _release_cb();
    }
    void set_release_cb(const ReleaseFuc& cb){
        _release_cb=cb;
    }
    uint32_t get_timeout(){
        return _timeout;
    }
    void cancel(){
        _cancel=true;
    }
};
class TimerWheel{
    using PtrTask=std::shared_ptr<TimerTask>;
    using WeakPtr =std::weak_ptr<TimerTask>;
    int _tick;//滴答指针
    int _capacity;
    std::vector<std::vector<PtrTask>> _wheel;//时间轮
    std::unordered_map<uint64_t,WeakPtr> _id_ptr_map;
    int _timer_fd;
    EventLoop* _loop;
    std::unique_ptr<Channel> _timerfd_channel;

    void remove_map(uint64_t id){
        _id_ptr_map.erase(id);
    }
    static int CreateTimerfd(){
         //创建定时器
        int timerfd = timerfd_create(CLOCK_MONOTONIC,0);
        if(timerfd<0){
            ERR_LOG("Timerfd create fail");
            abort();
        }
        itimerspec spec;
        spec.it_value.tv_sec=1;
        spec.it_value.tv_nsec=0;
        spec.it_interval.tv_sec=1;
        spec.it_interval.tv_nsec=0;
        timerfd_settime(timerfd,0,&spec,nullptr);
        return timerfd;
    }
    void Run(){
        _tick=(_tick+1)%_capacity;
        _wheel[_tick].clear();
    }
    void ReadFromTimerfd(){
        uint64_t count=0;
        int ret=read(_timer_fd,&count,sizeof(count));
        if(ret<0){
            ERR_LOG("Read from timerfd fail");
            abort();
        }
        return;
    }
    void OnTime(){
        ReadFromTimerfd();
        Run();
    }
    void AddTimerTaskInLoop(uint64_t id,uint32_t timeout,const TaskFunc& cb){
        PtrTask pt(new TimerTask(id,timeout,cb));
        pt->set_release_cb(std::bind(&TimerWheel::remove_map,this,id));
        _wheel[(_tick+timeout)%_capacity].push_back(pt);
        //std::cout<<"添加定时"<<((_tick+timeout)%_capacity)<<std::endl;
        WeakPtr weak(pt);
        _id_ptr_map[id] =weak;
    }
    void RefreshTimerTaskInLoop(uint64_t id){
        auto it =_id_ptr_map.find(id);
        if(it==_id_ptr_map.end()){
            return;
        }
        WeakPtr weak =it->second;
        PtrTask pt =weak.lock();
        uint32_t timeout =pt->get_timeout();
        _wheel[(_tick+timeout)%_capacity].push_back(pt);
        //std::cout<<"刷新定时"<<((_tick+timeout)%_capacity)<<std::endl;
    }
    void CancelTimerTaskInLoop(uint64_t id){
        auto it =_id_ptr_map.find(id);
        if(it==_id_ptr_map.end()){
            return;
        }
        WeakPtr weak =it->second;
        PtrTask pt =weak.lock();
        if(pt) pt->cancel();
    }
public:
    TimerWheel(EventLoop* loop)
    :_capacity(60)
    ,_wheel(_capacity)
    ,_tick(0)
    ,_timer_fd(CreateTimerfd())
    ,_loop(loop)
    ,_timerfd_channel(new Channel(_timer_fd,_loop))
    {
        _timerfd_channel->SetReadableEventCallBack(std::bind(&TimerWheel::OnTime,this));
        _timerfd_channel->LaunchMonitorReadableEvent();
    }
    void AddTimerTask(uint64_t id,uint32_t timeout,const TaskFunc& cb);
    void RefreshTimerTask(uint64_t id);
    void CancelTimerTask(uint64_t id);
    bool HasInTimerWheel(uint64_t id){
        auto it =_id_ptr_map.find(id);
        if(it==_id_ptr_map.end()){
            return false;
        }
        return true;
    }
   
};

class EventLoop{
private:
    std::thread::id _thread_id; //ID
    Poller _poller;//子模块poller
    int _event_fd;
    std::unique_ptr<Channel> _event_channel;//管理_event_fd
    using Func =std::function<void()>;
    std::vector<Func> _tasks_queue;//任务队列
    std::mutex _mutex;
    TimerWheel _wheel;//定时任务多个添加到同一个列表，如：_wheel[11]有多个

    static int CreateEventFd(){
        //int eventfd(unsigned int initval, int flags);
        int event_fd=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
        if(event_fd<0){
            ERR_LOG("Create eventfd fail");
            abort();
        }
        return event_fd;
    }
    void EventFdReadCallBack(){
        uint64_t counter =0;
        int ret =read(_event_fd,&counter,sizeof(counter));
        if(ret<0){
            if(errno==EINTR||errno==EAGAIN){
                return;
            }
            ERR_LOG("EventFd Read Fail");
            abort();
        }
        return;
    }
    void RunAllTask(){
        std::vector<Func> tasks;
        {
            std::unique_lock<std::mutex> lock(_mutex);
            tasks.swap(_tasks_queue);
        }
        for(auto fuc:tasks){
            fuc();
        }
    }
    void WakeUpPoll(){
        uint64_t num=1;
        int ret=write(_event_fd,&num,sizeof(num));
        if(ret<0){
            if(errno==EINTR) return;
            ERR_LOG("Event fd write fail");
            abort();
        }
        return;        
    }
public:
    EventLoop():_thread_id(std::this_thread::get_id())
               ,_event_fd(CreateEventFd())
               ,_event_channel(new Channel(_event_fd,this))
               ,_wheel(this)
    {
        _event_channel->SetReadableEventCallBack(std::bind(&EventLoop::EventFdReadCallBack,this));
        _event_channel->LaunchMonitorReadableEvent();
    }
    //运行eventloop
    void Start(){
        while(1){
            std::vector<Channel*> actives;
            _poller.Poll(actives);
            for(auto act:actives){
                //std::cout<<act->Fd()<<" ";
                act->Handle();
            }
            //std::cout<<std::endl;
            RunAllTask();
        }
    }
    bool IsInLoop(){
        return _thread_id==std::this_thread::get_id();
    }
    //在loop里执行任务,判断是否在同一个线程，在执行，不在添加到任务队列
    void RunInLoop(const Func& func){
        if(IsInLoop()){
            func();
        }
        else{
            AddToTaskQueue(func);
        }
    }
    void AddToTaskQueue(const Func& func){
         {
            std::unique_lock<std::mutex> lock(_mutex);
            _tasks_queue.push_back(func);
         }
         WakeUpPoll();
    }
    //更新监控
    void UpdateEvent(Channel* channel){_poller.UpdateEvent(channel);}
    void DeleteEvent(Channel* channel){_poller.DeleteEvent(channel);}
    
    void AddTimerTask(uint64_t id,uint32_t timeout,const TaskFunc& cb){_wheel.AddTimerTask(id,timeout,cb);}
    void RefreshTimerTask(uint64_t id){_wheel.RefreshTimerTask(id);}
    void CancelTimerTask(uint64_t id){_wheel.CancelTimerTask(id);}
    bool HasInTimerWheel(uint64_t id){return _wheel.HasInTimerWheel(id);}
};  
void Channel::CloseMonitor(){_poller->DeleteEvent(this);}
void Channel::Update(){_poller->UpdateEvent(this);}
void TimerWheel::AddTimerTask(uint64_t id,uint32_t timeout,const TaskFunc& cb){
    _loop->RunInLoop(std::bind(&TimerWheel::AddTimerTaskInLoop,this,id,timeout,cb));
}
void TimerWheel::RefreshTimerTask(uint64_t id){
    _loop->RunInLoop(std::bind(&TimerWheel::RefreshTimerTaskInLoop,this,id));
}
void TimerWheel::CancelTimerTask(uint64_t id){
    _loop->AddToTaskQueue(std::bind(&TimerWheel::CancelTimerTaskInLoop,this,id));
}


typedef enum{
    DISCONNECT,
    CONNECTING,
    CONNECTED,
    DISCONNECTING,//半关闭
}ConnStatu;

class Connection;
using PtrConnection =std::shared_ptr<Connection>;

//通信连接的管理
class Connection:public std::enable_shared_from_this<Connection>{
private:
    uint64_t _id;//connection id唯一标识 |也作为任务id
    ConnStatu _statu;//连接状态
    bool _inactive_destroy;//非活跃销毁
    
    EventLoop* _loop;
    int _fd;//socket fd
    Socket _socket;//管理_fd
    Channel _channel;
    Any _content;

    //用户设置的回调
    using ConnectedCallBack =std::function<void(const PtrConnection&)>;
    using MessageCallBack =std::function<void(const PtrConnection&,Buffer*)>;
    using EventCallBack =std::function<void(const PtrConnection&)>;
    using ClosedCallBack =std::function<void(const PtrConnection&)>;
    ConnectedCallBack _connected_cb;
    MessageCallBack _message_cb;
    EventCallBack _event_cb;
    ClosedCallBack _closed_cb;
    //服务器设置的回调
    ClosedCallBack _server_closed_cb;


    Buffer _outbuffer;//输出缓存区
    Buffer _inbuffer;// 输入缓冲区

    //channel管理的fd的事件回调函数
    void HandleRead(){
        //读到放到接收缓存区(报文不一定完整)
        char buf[65536]={0};
        ssize_t ret=_socket.NonBlockRecv(buf,sizeof(buf)/sizeof(char)-1);
        if(ret<0){
            return ShutDownInLoop();
        }
        _inbuffer.WriteAndPush(buf,ret);
        if(_inbuffer.ReadableSize()>0){
            _message_cb(shared_from_this(),&_inbuffer);
        }
    }
    void HandleWrite(){
        ssize_t ret=_socket.NonBlockSend(_outbuffer.ReadPos(),_outbuffer.ReadableSize());
        if(ret<0){
            if(_inbuffer.ReadableSize()>0){
                _message_cb(shared_from_this(),&_inbuffer);
            }
            return Release();
        }
        _outbuffer.MoveReaderIndex(ret);
        if(_outbuffer.ReadableSize()==0){
             _channel.CloseMonitorWritableEvent();
            if(_statu==DISCONNECTING){
                return Release();
            }
        }
    }
    void HandleEvent(){
        if(_inactive_destroy==true) _loop->RefreshTimerTask(_id);
        if(_event_cb) _event_cb(shared_from_this());
    }
    void HandleClose(){
        if(_inbuffer.ReadableSize()>0) _message_cb(shared_from_this(),&_inbuffer);
        return Release();
    }
    void HandleError(){
        HandleClose();
    }
    //1.修改连接状态    2.启动读事件监控    3.调用回调
    void EstablishInLoop(){
        //std::cout<<_statu<<std::endl;
        assert(_statu==CONNECTING);
        _statu=CONNECTED;
        _channel.LaunchMonitorReadableEvent();
        if(_connected_cb) _connected_cb(shared_from_this());
    }
    void SentInLoop(Buffer buf){
        if(_statu==DISCONNECT) return;
        _outbuffer.WriteBufferAndPush(buf);
        if(_channel.MonitorWritableEvent()==false){
            _channel.LaunchMonitorWritableEvent();
        }
    }
    //1.修改连接状态    2.处理缓存区    3.调用真正的释放函数
    void ShutDownInLoop(){
        assert(_statu==CONNECTED);
        _statu=DISCONNECTING; 
        if(_inbuffer.ReadableSize()>0) _message_cb(shared_from_this(),&_inbuffer);
        if(_outbuffer.ReadableSize()>0){
            if(_channel.MonitorWritableEvent()==false) _channel.LaunchMonitorWritableEvent();
        }
        if(_outbuffer.ReadableSize()==0)
            Release();
    }
    //要立即切换
    void SwitchProtocolsInLoop(const Any& content,const ConnectedCallBack& connected_cb,const MessageCallBack& message_cb,const EventCallBack& event_cb,const ClosedCallBack& closed_cb){
        SetContent(content);
        SetConnectedCallBack(connected_cb);
        SetMessageCallBack(message_cb);
        SetEventCallBack(event_cb);
        SetClosedCallBack(closed_cb);
    }
    //真正的释放接口
    void ReleaseInLoop(){
        //1.修改连接状态
        _statu=DISCONNECT;
        //2.移除事件监控
        _channel.CloseMonitor();
        //3.关闭fd
        _socket.Close();
        //4.如果还有定时任务，则取消
        if(_loop->HasInTimerWheel(_id)) _loop->CancelTimerTask(_id);
        //5.调用回调
        if(_closed_cb) _closed_cb(shared_from_this());
        if(_server_closed_cb) _server_closed_cb(shared_from_this());
    }
public:
    Connection(uint64_t id,EventLoop* loop,int fd):_id(id),
    _statu(CONNECTING),
    _inactive_destroy(false),
    _loop(loop),
    _fd(fd),
    _socket(_fd),
    _channel(_fd,_loop)
    {
        _channel.SetReadableEventCallBack(std::bind(&Connection::HandleRead,this));
        _channel.SetWritableEventCallBack(std::bind(&Connection::HandleWrite,this));
        _channel.SetEventCallBack(std::bind(&Connection::HandleEvent,this));
        _channel.SetCloseEventCallBack(std::bind(&Connection::HandleClose,this));
        _channel.SetErrorEventCallBack(std::bind(&Connection::HandleError,this));
    }
    ~Connection(){
        DEBUG_LOG("server closed");
    }
    void Establish(){
        _loop->RunInLoop(std::bind(&Connection::EstablishInLoop,this));
    }

    uint64_t Id(){return _id;}
    bool Connected(){return _statu==CONNECTED;}
    int Fd(){return _fd;}
    Any* Content(){return &_content;}
    void SetContent(const Any& content){ _content=content;}
    void SetConnectedCallBack(const ConnectedCallBack& cb){_connected_cb=cb;}
    void SetMessageCallBack(const MessageCallBack& cb){_message_cb=cb;}
    void SetEventCallBack(const EventCallBack& cb){_event_cb=cb;}
    void SetClosedCallBack(const ClosedCallBack& cb){_closed_cb=cb;}
    void SetSrvClosedCallBack(const ClosedCallBack& cb){ _server_closed_cb=cb;}
    //发送数据
    void Send(const char* data,size_t len){
        Buffer buf;
        buf.WriteAndPush(data,len);
        _loop->RunInLoop(std::bind(&Connection::SentInLoop,this,buf));
    }    
    //关闭连接
    void ShutDown(){
        _loop->RunInLoop(std::bind(&Connection::ShutDownInLoop,this));
    }
    void Release(){
        _loop->AddToTaskQueue(std::bind(&Connection::ReleaseInLoop,this));
    }
    //启动非活跃销毁功能
    void EnableInactiveDestroy(int sec){
        _inactive_destroy=true;
        if(_loop->HasInTimerWheel(_id)==true)
            return _loop->RefreshTimerTask(_id); 
        return _loop->AddTimerTask(_id,sec,std::bind(&Connection::Release,this));
    }
    //关闭非活跃销毁功能
    void DisenableInactiveDestroy(){
        _inactive_destroy =false;
        if(_loop->HasInTimerWheel(_id)==true)
            _loop->CancelTimerTask(_id);
    }
    //切换协议
    void SwitchProtocols(const Any& content,const ConnectedCallBack& connected_cb,const MessageCallBack& message_cb,const EventCallBack& _event_cb,const ClosedCallBack& _closed_cb){
        assert(_loop->IsInLoop()==true);
        _loop->RunInLoop(std::bind(&Connection::SwitchProtocolsInLoop,this,content,connected_cb,message_cb,_event_cb,_closed_cb));
    }
};
//连接器
class Acceptor{
private:
    EventLoop* _loop;
    Socket _socket;//管理连接套接字
    Channel _channel;
    using AcceptCallBack =std::function<void(int)>;
    AcceptCallBack _accpet_cb;
    void HandleRead(){
        int newfd=_socket.Accept();
        if(newfd<0){ 
            ERR_LOG("accept fail");
            return;
        }
        if(_accpet_cb) _accpet_cb(newfd);
    }
    static int CreateSrv(uint16_t port){
        Socket socket;
        bool ret=socket.CreateServer(port);
        if(ret<0){
            ERR_LOG("Create listen socket fail ");
            abort();
        }
        return socket.ReleaseFd();
    }
public:
    Acceptor(EventLoop* loop,uint16_t port):_loop(loop),_socket(CreateSrv(port)),_channel(_socket.Fd(),loop){
        _channel.SetReadableEventCallBack(std::bind(&Acceptor::HandleRead,this));
    }
    // ~Acceptor(){}
    void Listen(){
        _channel.LaunchMonitorReadableEvent();
    }
    void SetAcceptCallBack(const AcceptCallBack& cb){_accpet_cb=cb;}
};
//对EventLoop的封装，让它绑定到一个线程
class LoopThread{
private:

    EventLoop* _loop;
    std::mutex _mtx;
    std::condition_variable _cond;
    std::thread _thread;

    void ThreadEntry(){
        EventLoop loop;
        {
            std::unique_lock<std::mutex> lock(_mtx);
            _loop=&loop;
        }
        _cond.notify_all();
        loop.Start();
    }
public:
    LoopThread():_loop(nullptr),_thread(std::bind(&LoopThread::ThreadEntry,this)){}
    // ~LoopThread(){};
    EventLoop* GetLoop(){
        EventLoop* temp=nullptr;
        {
            std::unique_lock<std::mutex> lock(_mtx);
            _cond.wait(lock,[&](){return _loop!=nullptr;});   
            temp =_loop;
        }
        return temp;
    }
};
//分配EventLoop的池
class LoopThreadPool{
private:
    int _thread_count;
    int _allocate_idx;
    EventLoop* _baseloop;
    std::vector<LoopThread* > _threads;
    std::vector<EventLoop* > _loops;
public:
    LoopThreadPool(EventLoop* loop):_baseloop(loop),_thread_count(0),_allocate_idx(0){}
    void SetThreadCount(int count){
        _thread_count=count;
    }
    //对池的创建
    void Create(){
        _threads.resize(_thread_count);
        _loops.resize(_thread_count);
        for(int i=0;i<_thread_count;i++){
            _threads[i]=new LoopThread;
            _loops[i]=_threads[i]->GetLoop();
        }
    }
    //如果_thread_count>0,主从reactor，=0单reactor
    EventLoop* Allocate(){
        if(_thread_count==0) return _baseloop;
        _allocate_idx=(_allocate_idx+1)%_thread_count;
        return _loops[_allocate_idx];
    }
};