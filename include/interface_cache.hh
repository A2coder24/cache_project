#pragma once

namespace Cache{
    // 缓存调度接口
    template<typename Key, typename Value>
    class InterfacerCache {
        public:
            virtual ~InterfacerCache() = default;

            virtual void put(const Key& key, const Value& value) = 0;
            virtual Value get(const Key& key) = 0;
            virtual bool get(const Key& key, Value& value) = 0;

    };
}