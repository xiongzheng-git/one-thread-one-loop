#include<iostream>
#include<utility>
#include<cassert>
#include<typeinfo>
#include<string>

class any{
public:
    any():_content(nullptr){}
    template<class T>
    any(const T&val):_content(new holder<T>(val)){}
    
    // any(const any& val):_content(val._content){}
    any(const any& val):_content(val._content?val._content->clone():nullptr){}
    void swap(any&val){
        std::swap(_content,val._content);
    }
    template<class T>
    any& operator=(const T&val){
        _content=new holder<T>(val);
        return *this;
    }
    any& operator=(any&val){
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
    ~any(){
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

int main(){
    any a=1;
    any b=a;
    a=2;
    b=a;
    std::cout<<a.type().name()<<std::endl;
    int* c =a.get<int>();
    std::cout<<*c<<std::endl;
    // a=1.1;
    // double* d=a.get<double>();
    // std::cout<<*d<<std::endl;
    a='c';
    char* d=a.get<char>();
    std::cout<<*d<<std::endl;

    return 0;
}
