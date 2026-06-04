#pragma once

#include <cmath>
#include <vector>
#include <functional>
#include <mutex>
#include <limits>
#include <memory>
#include <algorithm>
#include <thread>
#include <unordered_map>

#include "../include/interface_cache.hh"

namespace Cache {
    template<typename Key, typename Value> class LfuCache;

    template<typename Key, typename Value>
    class FreqList {
        private:
            struct Node {
                Key key;
                Value value;
                size_t freq;
                
                std::weak_ptr<Node> pre;
                std::shared_ptr<Node> next;

                Node() : freq(0), next(nullptr) {}
                Node(const Key& key_, const Value& value_)
                : key(key_), value(value_), freq(1) {}
            };
        
            using NodePtr = std::shared_ptr<Node>;

            size_t freq;
            NodePtr dummyHead;
            NodePtr dummyTail;

            friend class LfuCache<Key, Value>;
    
        public:
            FreqList(size_t freq_) : freq(freq_) {
                dummyHead = std::make_shared<Node>();
                dummyTail = std::make_shared<Node>();

                dummyHead->next = dummyTail;
                dummyTail->pre = dummyHead;
            }

            ~FreqList() = default;


            bool isEmpty() const {
                return dummyHead->next == dummyTail;
            }

            NodePtr getHeadNode() const {
                return isEmpty() ? nullptr : dummyHead->next;
            }

            void remove(NodePtr ptr) {
                if(!ptr || ptr == dummyHead || ptr == dummyTail || !ptr->next) {
                    return;
                }

                auto sp = ptr->pre.lock();
                if(!sp) {
                    return;
                }
                
                sp->next = ptr->next;
                ptr->next->pre = sp;

                ptr->pre.reset();
                ptr->next.reset();

            }

            void insertTail(NodePtr ptr) {
                if(!ptr) {
                    return;
                }

                auto sp = dummyTail->pre.lock();
                if(!sp) {
                    return;
                }

                ptr->next = dummyTail;
                sp->next = ptr;

                ptr->pre = sp;
                dummyTail->pre = ptr;
            }
    };

    template<typename Key, typename Value>
    class LfuCache : public InterfacerCache<Key, Value> {
        private:
            using NodePtr = typename FreqList<Key, Value>::NodePtr;
            using Node = typename FreqList<Key, Value>::Node;

            size_t capacity;
            size_t minFreq;
            size_t maxAverageFreq;
            size_t curTotalNum;
            size_t curAverageFreq;
            std::unordered_map<Key, NodePtr> nodeMap;
            std::unordered_map<size_t, std::unique_ptr<FreqList<Key, Value>>> freqList;
            std::mutex mutex_;

        public:
            LfuCache(size_t capacity_, size_t maxAverageFreq_ = 1000000)
            : capacity(capacity_),
            maxAverageFreq(maxAverageFreq_),
            minFreq(std::numeric_limits<size_t>::max()),
            curTotalNum(0),
            curAverageFreq(0) {}


            void put(const Key& key_, const Value& value_) override {
                if(capacity == 0) {
                    return;
                }
                
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = nodeMap.find(key_);
                if(it != nodeMap.end()) {
                    it->second->value = value_;
                    updateList(it->second);

                    return;
                }

                addElement(key_, value_);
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
                    value_ = it->second->value;
                    
                    updateList(it->second);

                    return true;
                }

                return false;
            }

        private:
            void updateList(NodePtr ptr) {
                if(!ptr) {
                    return;
                }

                size_t oldFreq = ptr->freq;

                fromListRemoveNode(ptr);

                ptr->freq++;

                insertNodeToList(ptr);

                if(minFreq == oldFreq && freqList.find(oldFreq) == freqList.end()) {
                    minFreq = ptr->freq;
                }

                updateAccessRecord();
            }

            void addElement(const Key& key_, const Value& value_) {
                if(nodeMap.size() >= capacity) {
                    kickOut();
                }

                NodePtr ptr = std::make_shared<Node>(key_, value_);
                insertNodeToList(ptr);
                nodeMap[key_] = ptr;
                minFreq = 1;
                updateAccessRecord();
            }

            void kickOut() {
                if(freqList.find(minFreq) == freqList.end()) {
                    return;
                }
                
                NodePtr ptr = freqList[minFreq]->getHeadNode();
                if(!ptr) {
                    return;
                }

                fromListRemoveNode(ptr);
                nodeMap.erase(ptr->key);

                updateAccessRecord(ptr->freq);
            }

            void handleOverMaxAverageFreq() {
                if(nodeMap.empty()) {
                    return;
                }

                for(auto it = nodeMap.begin(); it != nodeMap.end(); it++) {
                    NodePtr ptr = it->second;
                    fromListRemoveNode(ptr);

                    size_t oldFreq = ptr->freq;
                    size_t decay = maxAverageFreq / 2;

                    ptr->freq = oldFreq > decay ? oldFreq - decay : 1;
                    curTotalNum -= oldFreq - ptr->freq;
                    insertNodeToList(ptr);
                }

                curAverageFreq = curTotalNum / nodeMap.size();

                updateMinFreq();
            }
            
            void updateAccessRecord(size_t num) {
                curTotalNum = curTotalNum >= num ? curTotalNum - num : 0;
                curAverageFreq = nodeMap.empty() ? 0 : curTotalNum / nodeMap.size();
            }

            void updateAccessRecord() {
                curTotalNum++;
                curAverageFreq = nodeMap.empty() ? 0 : curTotalNum / nodeMap.size();

                if(curAverageFreq > maxAverageFreq) {
                    handleOverMaxAverageFreq();
                }
            }

            void updateMinFreq() {
                minFreq = std::numeric_limits<size_t>::max();

                if(freqList.empty()) {
                    return;
                }

                for(auto it = freqList.begin(); it != freqList.end(); it++) {
                    minFreq = std::min(minFreq, it->second->freq);
                }
            }

            void insertNodeToList(NodePtr ptr) {
                if(!ptr) {
                    return;
                }

                size_t freq = ptr->freq;

                if(freqList.find(freq) == freqList.end()) {
                    freqList[freq] = std::make_unique<FreqList<Key, Value>>(freq);
                }

                freqList[freq]->insertTail(ptr);

            }

            void fromListRemoveNode(NodePtr ptr) {
                if(!ptr) {
                    return;
                }

                size_t freq = ptr->freq;

                freqList[freq]->remove(ptr);

                if(freqList[freq]->isEmpty()) {
                    freqList.erase(freq);
                }
            }
    };

    template<typename Key, typename Value>
    class LfuHashCache : public InterfacerCache<Key, Value> {
        private:
            size_t capacity;
            size_t sliceNum; 
            std::vector<std::unique_ptr<LfuCache<Key, Value>>> lfuSliceCaches_; 

        public:
            LfuHashCache(size_t capacity_, int sliceNum_, int maxAverageNum = 10)
            : capacity(capacity_),
            sliceNum(sliceNum_ > 0 ? sliceNum_ : std::thread::hardware_concurrency()) {
                size_t sliceSize = std::ceil(capacity / static_cast<double>(sliceNum));

                for(int i = 0; i < sliceNum; ++i) {
                    lfuSliceCaches_.emplace_back(new LfuCache<Key, Value>(sliceSize, maxAverageNum));
                }
            }
            void put(Key key, Value value) override {
                size_t sliceIndex = Hash(key) % sliceNum;
                lfuSliceCaches_[sliceIndex]->put(key, value);
            }

            bool get(Key key, Value& value) override {
                size_t sliceIndex = Hash(key) % sliceNum;
                return lfuSliceCaches_[sliceIndex]->get(key, value);
            }

            Value get(Key key) override {
                Value value;
                get(key, value);
                return value;
            }

        private:
            size_t Hash(const Key& key) {
                std::hash<Key> hashFunc;
                return hashFunc(key);
            }
    };
};
