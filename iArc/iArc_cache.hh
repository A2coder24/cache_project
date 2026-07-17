#pragma once

#include "../include/interface_cache.hh"
#include "../iLru/lru_cache.hh"


namespace Cache {
    template <typename Key, typename Value>
    class ArcCache : public InterfacerCache<Key, Value> {
        private:
            using ArcLru = LruCache<Key, Value>;

            size_t capacity;
            std::unique_ptr<ArcLru> T1;
            std::unique_ptr<ArcLru> T1Ghost;
            std::unique_ptr<ArcLru> T2;
            std::unique_ptr<ArcLru> T2Ghost;
            std::mutex mutex_;

        public:
            ArcCache(size_t capacity_) 
            : capacity(capacity_)
            , T1(std::make_unique<ArcLru>(capacity_ / 2))
            , T1Ghost(std::make_unique<ArcLru>(capacity_))
            , T2(std::make_unique<ArcLru>(capacity_ - T1->getCapacity()))
            , T2Ghost(std::make_unique<ArcLru>(capacity_)) {}


            void put(const Key& key_, const Value& value_) override {
                if(capacity == 0) {
                    return;
                }

                std::lock_guard<std::mutex> lock(mutex_);
                Value existValue{};
                Key key{};
                Value value{};

                bool inT2 = T2->get(key_, existValue);
                if(inT2) {
                    // 节点在T2中, 更新节点
                    T2->put(key_, value_);

                    return;
                }

                bool inT2Ghost = T2Ghost->get(key_, existValue);
                if(inT2Ghost) {
                    inT2GhostAdjust(key_, value_);

                    return;
                }

                bool inT1 = T1->get(key_, existValue);
                if(inT1) {
                    inT1Adjust(key_, value_);

                    return;
                } 
                
                bool inT1Ghost = T1Ghost->get(key_, existValue);
                if(inT1Ghost) {
                    inT1GhostAdjust(key_, value_);

                    return;
                }

                if(T1->isFull()) {
                    T1->removeHead(key, value);
                    T1Ghost->put(key, value);
                }

                T1->put(key_, value_); 
            }

            Value get(const Key& key_) override {
                Value value{};
                get(key_, value);
                return value;
            }

            bool get(const Key& key_, Value& value_) override {
                if(capacity == 0) {
                    return false;
                }

                std::lock_guard<std::mutex> lock(mutex_);
                Key key{};
                Value value{};

                bool inT2 = T2->get(key_, value_);
                if(inT2) {
                    return true;
                }

                bool inT2Ghost = T2Ghost->get(key_, value_);
                if(inT2Ghost) {
                    inT2GhostAdjust(key_, value_);

                    return true;
                }

                bool inT1 = T1->get(key_, value_);
                if(inT1) {
                    inT1Adjust(key_, value_);
                    
                    return true;
                } 
                
                bool inT1Ghost = T1Ghost->get(key_, value_);
                if(inT1Ghost) {
                    inT1GhostAdjust(key_, value_);

                    return true;
                }
                
                return false;
            }
        
        private:
            void inT1GhostAdjust(const Key& key_, const Value& value_) {
                Key key{};
                Value value{};

                if(T1->getCapacity() < capacity) {
                    // 节点在T1Ghost中
                    // 从T1Ghost中删除，减少T2容量，增加T1容量，最新节点插入到T2中
                    T1Ghost->remove(key_);

                    // T2两种情况
                    // 1、不满
                    // 2、满，把T2头节点，插入T2Ghost
                    if(T2->isFull()) {
                        T2->removeHead(key, value);
                        T2Ghost->put(key, value);
                    }
                    T2->decreaseCapacity();
                    T1->increaseCapacity();

                    if (T2->isFull()){
                        T2->removeHead(key, value);
                        T2Ghost->put(key, value);
                    }
                    T2->put(key_, value_);
                } else {
                    T1Ghost->remove(key_);

                    T1->removeHead(key, value);
                    T1Ghost->put(key, value);
                    T1->put(key_, value_);
                }

            }  
        

            void inT2GhostAdjust(const Key& key_, const Value& value_) {
                Key key{};
                Value value{};

                if(T2->getCapacity() < capacity) {
                    // 节点在T2Ghost中
                    // 从T2Ghost中删除，减少T1容量，增加T2容量，最新节点插入到T2中
                    T2Ghost->remove(key_);

                    T2->increaseCapacity();
                    T2->put(key_, value_);

                    if(T1->isFull()) {
                        T1->removeHead(key, value);
                        T1Ghost->put(key, value);
                    }
                    T1->decreaseCapacity();
                } else {
                    T2Ghost->remove(key_);

                    T2->removeHead(key, value);
                    T2Ghost->put(key, value);
                    T2->put(key_, value_);
                }

            }


            void inT1Adjust(const Key& key_, const Value& value_) {
                Key key{};
                Value value{};

                // 节点在T1中
                // 从T1中删除，最新节点插入到T2中
                T1->remove(key_);

                // T2的两种情况：
                // 1、不满，直接插入最新节点
                // 2、满，把T2头节点，插入T2Ghost，然后插入最新节点
                if(T2->isFull()) {
                    T2->removeHead(key, value);
                    T2Ghost->put(key, value);
                }

                T2->put(key_, value_);
            }
    };
};


