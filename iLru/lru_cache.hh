#pragma once

#include <unordered_map>
#include <memory>
#include <mutex>
#include <functional>
#include <thread>
#include <cmath>
#include <vector>

#include "../include/interface_cache.hh"

namespace Cache {
    template<typename Key, typename Value> class LruCache;
    
    template<typename Key, typename Value>
    class NodeLru {
        private:
            Key key;
            Value value;

            std::weak_ptr<NodeLru<Key, Value>> pre;
            std::shared_ptr<NodeLru<Key, Value>> next;

            friend class LruCache<Key, Value>;
        public:
            NodeLru() = default;
            NodeLru(const Key& key_, const Value& value_)
            : key(key_), value(value_), next(nullptr) {}


            Key getKey() const { return key; }
            Value getValue() const { return value; }
            void setValue(const Value& value_) { value = value_; }
    };

    template<typename Key, typename Value>
    class LruCache : public InterfacerCache<Key, Value> {
        private:
            using Node = NodeLru<Key, Value>;
            using NodePtr = std::shared_ptr<Node>;

            size_t capacity;
            NodePtr dummyHead;
            NodePtr dummyTail;
            std::unordered_map<Key, NodePtr> nodeMap;
            std::mutex mutex_;
        public:
            LruCache(size_t capacity_)
            : capacity(capacity_) {
                dummyHead = std::make_shared<Node>(Key{}, Value{});
                dummyTail = std::make_shared<Node>(Key{}, Value{});

                dummyHead->next = dummyTail;
                dummyTail->pre = dummyHead;
            }

            void put(const Key& key_, const Value& value_) override {
                if(capacity == 0) {
                    return;
                }
                
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = nodeMap.find(key_);
                if(it != nodeMap.end()) {
                    it->second->setValue(value_);

                    moveTail(it->second);
                    return;
                }

                addNode(key_, value_);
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
                auto it = nodeMap.find(key_);
                if(it != nodeMap.end()) {
                    value_ = it->second->getValue();

                    moveTail(it->second);
                    return true;
                }

                return false;
            }

            void remove(const Key& key_) {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = nodeMap.find(key_);
                if(it != nodeMap.end()) {
                    erase(it->second);
                    nodeMap.erase(it);
                }
            }

            bool isFull() const { return nodeMap.size() == capacity; }
            bool isEmpty() const { return nodeMap.size() == 0; }

            void removeHead(Key& key_, Value& value_) {
                if(isEmpty()) {
                    return;
                }

                std::lock_guard<std::mutex> lock(mutex_);
                NodePtr headPtr = dummyHead->next;

                key_ = headPtr->getKey();
                value_ = headPtr->getValue();

                erase(headPtr);
                nodeMap.erase(key_);
            }

            void increaseCapacity() { capacity++; }
            void decreaseCapacity() { capacity--; }

            size_t getCapacity() const { return capacity; }
        
        private:
            void moveTail(NodePtr ptr) {
                if(!ptr || ptr->next == dummyTail) {
                    return;
                }

                erase(ptr);

                insertTail(ptr);
            }

            void addNode(const Key& key_, const Value& value_) {
                if(nodeMap.size() >= capacity) {
                    Key key = dummyHead->next->getKey();
                    erase(dummyHead->next);
                    nodeMap.erase(key);
                }

                NodePtr ptr = std::make_shared<Node>(key_, value_);
                
                insertTail(ptr);
                nodeMap.insert(std::pair<Key, NodePtr>{key_, ptr});
            }

            void erase(NodePtr ptr) {
                if(!ptr || !ptr->next) {
                    return;
                }

                auto sp = ptr->pre.lock();
                if(!sp) {
                    return;
                }

                sp->next = ptr->next;
                ptr->next->pre = sp;

                ptr->next = nullptr;
            }

            void insertTail(NodePtr ptr) {
                if(!ptr) {
                    return;
                }

                auto sp = dummyTail->pre.lock();
                if(!sp) {
                    return;
                }

                ptr->pre = sp;
                dummyTail->pre = ptr;

                ptr->next = dummyTail;
                sp->next = ptr;
            }

    };


    template<typename Key, typename Value>
    class LruKCache : public LruCache<Key, Value> {
        private:
            struct Record {
                Value value{};
                size_t count{0};

                public:
                    Record() = default;
                    Record(const Value& value_)
                    : value(value_),
                    count(1) {}

                    ~Record() = default;


                    Value getValue() const { return value; }
                    size_t getCount() const { return count; }

                    void setValue(const Value& value_) { value = value_; }
                    void increaseCount() { count++; }
            };

            size_t k;
            std::unique_ptr<LruCache<Key, Record>> historyList;

        public:
            LruKCache(size_t capacity_, size_t historyCapacity_, size_t k_)
            : LruCache<Key, Value>(capacity_),
            historyList(std::make_unique<LruCache<Key, Record>>(historyCapacity_)),
            k(k_ > 1 ? k_ : 2) {}
        
            void put(const Key& key_, const Value& value_) override {
                Value existValue{};
                bool inMainCache = LruCache<Key, Value>::get(key_, existValue);

                if(inMainCache) {
                    LruCache<Key, Value>::put(key_, value_);
                    return;
                }

                Record historyRecord = historyList->get(key_);


                if(historyRecord.getCount() + 1 >= k) {
                    historyList->remove(key_);

                    LruCache<Key, Value>::put(key_, value_);

                    return;
                }

                historyRecord.increaseCount();
                historyRecord.setValue(value_);
                historyList->put(key_, historyRecord);
            }

            Value get(const Key& key_) override {
                Value value{};
                get(key_, value);
                return value;
            }

            bool get(const Key& key_, Value& value_) override {
                bool inMainCache = LruCache<Key, Value>::get(key_, value_);

                if(inMainCache) {
                    return true;
                }

                Record existHistoryRecord{};
                bool inHistoryCache = historyList->get(key_, existHistoryRecord);
                if(!inHistoryCache) {
                    return false;
                }

                if(existHistoryRecord.getCount() + 1 >= k) {
                    value_ = existHistoryRecord.getValue();
                    historyList->remove(key_);
                    LruCache<Key, Value>::put(key_, value_);

                    return true;
                }


                existHistoryRecord.increaseCount();
                historyList->put(key_, existHistoryRecord);
                
                return false;
            }

    };

    template<typename Key, typename Value>
    class LruHashCache : public InterfacerCache<Key, Value> {
        private:
            size_t capacity;
            size_t sliceNum;
            std::vector<std::unique_ptr<LruCache<Key, Value>>> sliceCache;
        
        public:
            LruHashCache(size_t capacity_, size_t sliceNum_)
            : capacity(capacity_),
            sliceNum(sliceNum_ > 0 ? sliceNum_ : std::thread::hardware_concurrency()) {
                size_t size = std::ceil(capacity / static_cast<double>(sliceNum));
                for(size_t i = 0; i < sliceNum; i++) {
                    sliceCache.emplace_back(new LruCache<Key, Value>(size));
                }
            }

            void put(const Key& key_, const Value& value_) override {
                size_t sliceIndex = Hash(key_);
                sliceCache[sliceIndex]->put(key_, value_);
            }

            Value get(const Key& key_) override {
                Value value{};
                get(key_, value);
                return value;
            }

            bool get(const Key& key_, Value& value_) override {
                size_t sliceIndex = Hash(key_);

                return sliceCache[sliceIndex]->get(key_, value_);
            }


        private:
            size_t Hash(const Key& key)
            {
                std::hash<Key> hashFunc;
                return hashFunc(key) % sliceNum;
            }
    };

};