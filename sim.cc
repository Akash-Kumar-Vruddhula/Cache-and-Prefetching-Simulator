#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include <vector>
#include <cmath>
#include <bitset>
#include <string>
#include <iostream>
#include "sim.h"

using namespace std;

class Prefetcher {
public:
    uint32_t N; // Number of lines to prefetch
    uint32_t M; // Distance between prefetched lines

    vector<uint32_t> prefetch_data;
    uint32_t prefetches = 0;

    Prefetcher(uint32_t N, uint32_t M) {
        this->N = N;
        this->M = M;
    }

    int prefetch_miss(uint32_t addr) {
        int current_size = prefetch_data.size();

        // Hit condition
        for (auto it = prefetch_data.begin(); it != prefetch_data.end(); ++it) {
            uint32_t block_addr = *it;
            if (addr >= block_addr && addr < (block_addr + M)) {
                // perform lru
                prefetch_data.erase(it);
                prefetch_data.insert(prefetch_data.begin(), addr + 1);
                prefetches += addr - block_addr + 1; 
                return 1;
            }
        }

        // Miss condition
        if (current_size < N) {
            prefetch_data.insert(prefetch_data.begin(), addr + 1);
            prefetches += M;
            return 0;
        } else {
            prefetch_data.pop_back();
            prefetch_data.insert(prefetch_data.begin(), addr + 1);
            prefetches += M;
            return 0;
        }
        
    }

    int prefetch_hit(uint32_t addr) {
        int current_size = prefetch_data.size();

        // Hit condition
        for (auto it = prefetch_data.begin(); it != prefetch_data.end(); ++it) {
            uint32_t block_addr = *it;
            if (addr >= block_addr && addr < (block_addr + M)) {
                // perform lru
                prefetch_data.erase(it);
                prefetch_data.insert(prefetch_data.begin(), addr + 1);
                prefetches += addr - block_addr + 1; 
                return 1;
            }
        }

        return 0;
        
    }

    void print_prefetch_data() {
        cout << "===== Stream Buffer(s) contents =====" << endl;
        for (auto addr : prefetch_data) {
            for (uint32_t i = 0; i < M; i++) {
                cout << hex << (addr + i) << " ";
            }
            cout << endl;
        }
    }

};

class Cache {
public:
    uint32_t size;
    uint32_t assoc;
    uint32_t blocksize;
    uint32_t sets;
    uint32_t offset_bits;
    uint32_t index_bits;

    uint32_t reads = 0;
    uint32_t read_misses = 0;
    uint32_t writes = 0;
    uint32_t write_misses = 0;
    double miss_rate = 0;
    uint32_t writebacks = 0;

    Cache* next_cache = nullptr;
    Prefetcher* prefetcher = nullptr;

    struct CacheBlock {
        uint32_t tag;
        int valid = 0;
        int dirty = 0;
    };

    vector<CacheBlock*>* sets_data;

    Cache(uint32_t size, uint32_t assoc, uint32_t blocksize) {
        this->size = size;
        this->assoc = assoc;
        this->blocksize = blocksize;

        if (blocksize == 0 || assoc == 0) {
            sets = 0;
        } else {
            sets = size / (blocksize * assoc);
        }

        if (blocksize > 0) {
            offset_bits = log2(blocksize);
        }
        else {
            offset_bits = 0;
        }

        if (sets > 0) {
            index_bits = log2(sets);
        }
        else {
            index_bits = 0;
        }

        sets_data = new vector<CacheBlock*>[sets];
        for (uint32_t i = 0; i < sets; i++) {
            sets_data[i].reserve(assoc);
        }
    }

    ~Cache() {
        for (uint32_t i = 0; i < sets; i++) {
            for (auto block : sets_data[i]) {
                delete block;
            }
        }
        delete[] sets_data;
    }

    void update_next_cache(Cache* next_cache) {
        this->next_cache = next_cache;
    }

    void set_prefetcher(Prefetcher* prefetcher) {
        this->prefetcher = prefetcher;
    }

    uint32_t read(uint32_t addr) {
        string binaryString = bitset<32>(addr).to_string();

        string offset_substr = binaryString.substr(32 - offset_bits, offset_bits);
        string index_substr = binaryString.substr(32 - offset_bits - index_bits, index_bits);
        string tag_substr = binaryString.substr(0, 32 - offset_bits - index_bits);
        string prefetch_substr = binaryString.substr(0, 32 - offset_bits);

        uint32_t index;
        uint32_t offset = stoul(offset_substr, nullptr, 2);
        if (index_bits == 0) {
            index = 0;
        } else {
            index = stoul(index_substr, nullptr, 2);
        }
        uint32_t tag = stoul(tag_substr, nullptr, 2);
        uint32_t prefetch_tag = stoul(prefetch_substr, nullptr, 2);

        reads++;

        // Hit condition
        for (auto it = sets_data[index].begin(); it != sets_data[index].end(); ++it) {
            CacheBlock* block = *it;
            if (block->valid == 1 && block->tag == tag) {
                sets_data[index].erase(it);
                sets_data[index].push_back(block);
                if (prefetcher != nullptr) {
                    prefetcher->prefetch_hit(prefetch_tag);
                }
                return 1;
            }
        }

        if (prefetcher != nullptr) {
            int prefetch_result = prefetcher->prefetch_miss(prefetch_tag);

            if (prefetch_result == 1) {
                read_misses--;
            }
        }

        read_misses++;

        // Miss condition
        if (sets_data[index].size() < assoc) {
            CacheBlock* newBlock = new CacheBlock();
            newBlock->tag = tag;
            newBlock->valid = 1;
            newBlock->dirty = 0;
            sets_data[index].push_back(newBlock);
        } else {
            CacheBlock* lruBlock = sets_data[index].front();
            if (lruBlock && lruBlock->dirty == 1) {
                writebacks++;
                uint32_t og_addr = (lruBlock->tag << (index_bits + offset_bits)) | (index << offset_bits);
                if (next_cache != nullptr) {
                    next_cache->write(og_addr);
                }
            }
            delete lruBlock;
            sets_data[index].erase(sets_data[index].begin());
            CacheBlock* newBlock = new CacheBlock();
            newBlock->tag = tag;
            newBlock->valid = 1;
            newBlock->dirty = 0;
            sets_data[index].push_back(newBlock);
        }

        if (next_cache != nullptr) {
            next_cache->read(addr);
        }

        return 0;
    }

    uint32_t write(uint32_t addr) {
        string binaryString = bitset<32>(addr).to_string();

        string offset_substr = binaryString.substr(32 - offset_bits, offset_bits);
        string index_substr = binaryString.substr(32 - offset_bits - index_bits, index_bits);
        string tag_substr = binaryString.substr(0, 32 - offset_bits - index_bits);
        string prefetch_substr = binaryString.substr(0, 32 - offset_bits);

        uint32_t index;
        uint32_t offset = stoul(offset_substr, nullptr, 2);
        if (index_bits == 0) {
            index = 0;
        } else {
            index = stoul(index_substr, nullptr, 2);
        }
        uint32_t tag = stoul(tag_substr, nullptr, 2);
        uint32_t prefetch_tag = stoul(prefetch_substr, nullptr, 2);

        writes++;

        // Hit condition
        for (auto it = sets_data[index].begin(); it != sets_data[index].end(); ++it) {
            CacheBlock* block = *it;
            if (block->valid == 1 && block->tag == tag) {
                sets_data[index].erase(it);
                block->dirty = 1;
                sets_data[index].push_back(block); // Move to MRU
                if (prefetcher != nullptr) {
                    prefetcher->prefetch_hit(prefetch_tag);
                }
                return 1;
            }
        }

        if (prefetcher != nullptr) {
            int prefetch_result = prefetcher->prefetch_miss(prefetch_tag);

            if (prefetch_result == 1) {
                write_misses--;
            }
        }

        write_misses++;

        // Miss condition
        CacheBlock* newBlock = new CacheBlock();
        newBlock->tag = tag;
        newBlock->valid = 1;
        newBlock->dirty = 1;

        if (sets_data[index].size() < assoc) {
            sets_data[index].push_back(newBlock); // Insert at MRU
        } else {
            CacheBlock* lruBlock = sets_data[index].front();
            if (lruBlock->dirty == 1) {
                writebacks++;
                uint32_t og_addr = (lruBlock->tag << (index_bits + offset_bits)) | (index << offset_bits);
                if (next_cache != nullptr) {
                    next_cache->write(og_addr);
                }
            }
            delete lruBlock;
            sets_data[index].erase(sets_data[index].begin());
            sets_data[index].push_back(newBlock); // Insert at MRU
        }

        if (next_cache != nullptr) {
            next_cache->read(addr); // Fetch for write-allocate
        }

        return 0;
    }

    void print_cache_sets() {
        for (uint32_t i = 0; i < sets; i++) {
            cout << "set " << dec << i << ":";
            for (auto it = sets_data[i].rbegin(); it != sets_data[i].rend(); ++it) {
                CacheBlock* block = *it;
                if (block && block->valid == 1) {
                    cout << " " << hex << block->tag;
                    if (block->dirty == 1) {
                        cout << " D";
                    }
                }
            }
            cout << endl;
        }
    }
};

void print_measurements(Cache& L1, Cache& L2, Prefetcher& prefetcher, uint32_t L2_SIZE) {
    double L1_miss_rate = (L1.reads + L1.writes > 0) ? 
        static_cast<double>(L1.read_misses + L1.write_misses) / (L1.reads + L1.writes) : 0.0;
    double L2_miss_rate = (L2.reads > 0) ? 
        static_cast<double>(L2.read_misses) / L2.reads : 0.0;
    
    uint32_t L1_prefetches = (L1.prefetcher != nullptr) ? L1.prefetcher->prefetches : 0;
    uint32_t L2_prefetches = (L2.prefetcher != nullptr) ? L2.prefetcher->prefetches : 0;
    
    uint32_t memory_traffic = (L2_SIZE > 0) ? 
        (L2.read_misses + L2.write_misses + L2.writebacks + L2_prefetches) :
        (L1.read_misses + L1.write_misses + L1.writebacks + L1_prefetches);

    cout << fixed;
    cout.precision(4);
    cout << "===== Measurements =====" << endl;
    cout << "a. L1 reads: " << dec << L1.reads << endl;
    cout << "b. L1 read misses: " << dec << L1.read_misses << endl;
    cout << "c. L1 writes: " << dec << L1.writes << endl;
    cout << "d. L1 write misses: " << dec << L1.write_misses << endl;
    cout << "e. L1 miss rate: " << L1_miss_rate << endl;
    cout << "f. L1 writebacks: " << dec << L1.writebacks << endl;
    cout << "g. L1 prefetches: " << dec << L1_prefetches << endl;
    cout << "h. L2 reads (demand): " << dec << L2.reads << endl;
    cout << "i. L2 read misses (demand): " << dec << L2.read_misses << endl;
    cout << "j. L2 reads (prefetch): " << dec << 0 << endl;
    cout << "k. L2 read misses (prefetch): " << dec << 0 << endl;
    cout << "l. L2 writes: " << dec << L2.writes << endl;
    cout << "m. L2 write misses: " << dec << L2.write_misses << endl;
    cout << "n. L2 miss rate: " << L2_miss_rate << endl;
    cout << "o. L2 writebacks: " << dec << L2.writebacks << endl;
    cout << "p. L2 prefetches: " << dec << L2_prefetches << endl;
    cout << "q. memory traffic: " << dec << memory_traffic << endl;
    
}

int main(int argc, char *argv[]) {
    FILE *fp;
    char *trace_file;
    cache_params_t params;
    char rw;
    uint32_t addr;

    if (argc != 9) {
        printf("Error: Expected 8 command-line arguments but was provided %d.\n", (argc - 1));
        exit(EXIT_FAILURE);
    }

    params.BLOCKSIZE = (uint32_t)atoi(argv[1]);
    params.L1_SIZE = (uint32_t)atoi(argv[2]);
    params.L1_ASSOC = (uint32_t)atoi(argv[3]);
    params.L2_SIZE = (uint32_t)atoi(argv[4]);
    params.L2_ASSOC = (uint32_t)atoi(argv[5]);
    params.PREF_N = (uint32_t)atoi(argv[6]);
    params.PREF_M = (uint32_t)atoi(argv[7]);
    trace_file = argv[8];

    fp = fopen(trace_file, "r");
    if (fp == (FILE *)NULL) {
        printf("Error: Unable to open file %s\n", trace_file);
        exit(EXIT_FAILURE);
    }

    printf("===== Simulator configuration =====\n");
    printf("BLOCKSIZE:  %u\n", params.BLOCKSIZE);
    printf("L1_SIZE:    %u\n", params.L1_SIZE);
    printf("L1_ASSOC:   %u\n", params.L1_ASSOC);
    printf("L2_SIZE:    %u\n", params.L2_SIZE);
    printf("L2_ASSOC:   %u\n", params.L2_ASSOC);
    printf("PREF_N:     %u\n", params.PREF_N);
    printf("PREF_M:     %u\n", params.PREF_M);
    printf("trace_file: %s\n", trace_file);
    printf("\n");

    Cache L1(params.L1_SIZE, params.L1_ASSOC, params.BLOCKSIZE);
    Cache L2(params.L2_SIZE, params.L2_ASSOC, params.BLOCKSIZE);
    Prefetcher prefetcher(params.PREF_N, params.PREF_M);
    if (params.L2_SIZE > 0) {
        if (params.PREF_N > 0 && params.PREF_M > 0) {
            L2.set_prefetcher(&prefetcher);
        }
        L1.update_next_cache(&L2);
    } else if (params.PREF_N > 0 && params.PREF_M > 0) {
        L1.set_prefetcher(&prefetcher);
    }

    while (fscanf(fp, "%c %x\n", &rw, &addr) == 2) {
        if (rw == 'r') {
            L1.read(addr);
        } else if (rw == 'w') {
            L1.write(addr);
        } else {
            printf("Error: Unknown request type %c.\n", rw);
            exit(EXIT_FAILURE);
        }
    }

    printf("===== L1 contents =====\n");
    L1.print_cache_sets();
    printf("\n");

    if (params.L2_SIZE > 0) {
        printf("===== L2 contents =====\n");
        L2.print_cache_sets();
        printf("\n");
    }

    if (params.PREF_N > 0 && params.PREF_M > 0) {
        prefetcher.print_prefetch_data();
        printf("\n");
    }

    print_measurements(L1, L2, prefetcher, params.L2_SIZE);

    return 0;
}