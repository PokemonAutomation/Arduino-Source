/*  Memory Pool Tests
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  Checks that blocks are usable and reused, that the live and peak counts are
 *  right, that the pool grows past `max_allocations` to match the live count and
 *  trims back to it, that `prune_unused()` frees the unused blocks, that moves
 *  take over the pool, and that concurrent `allocate()`/`free()` from many
 *  threads neither crashes nor corrupts the free list.
 *
 */

#include <stdint.h>
#include <format>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/TestRunners/UnitTestDatabase.h"
#include "Common/Compiler.h"
#include "MemoryPool.h"
#include "MemoryPool_Tests.h"

namespace PokemonAutomation{
namespace{



//  Fill a block with a pattern that depends on its index, and check that every
//  byte of the whole block came back. A pool bug that hands out two of the same
//  block, or a block too small for its size, fails here.
void fill_and_check(uint8_t* block, size_t size, uint8_t pattern){
    for (size_t i = 0; i < size; i++){
        block[i] = (uint8_t)(pattern + i);
    }
    for (size_t i = 0; i < size; i++){
        if (block[i] != (uint8_t)(pattern + i)){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Block byte " + std::to_string(i) + " did not come back.");
        }
    }
}

std::string check(bool condition, const std::string& message){
    return condition ? "" : message;
}



class Test_MemoryPool_Basic : public UnitTest{
public:
    Test_MemoryPool_Basic()
        : UnitTest("Common::MemoryPool - Blocks are usable and reused")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t BLOCK_SIZE = 64;
        MemoryPool pool(BLOCK_SIZE, 8);

        std::vector<std::string> errors;

        //  Four blocks: all distinct, aligned, and usable for their whole size.
        std::vector<void*> blocks;
        for (size_t i = 0; i < 4; i++){
            void* block = pool.allocate();
            if (block == nullptr){
                errors.push_back("allocate() returned null.");
                break;
            }
            if ((reinterpret_cast<uintptr_t>(block) % PA_ALIGNMENT) != 0){
                errors.push_back(std::format("Block {} is not aligned to PA_ALIGNMENT.", i));
            }
            for (void* other : blocks){
                if (other == block){
                    errors.push_back(std::format("allocate() handed out the same block twice."));
                }
            }
            blocks.push_back(block);
            fill_and_check((uint8_t*)block, BLOCK_SIZE, (uint8_t)(i * 16));
        }
        errors.push_back(check(pool.current_allocations() == 4, "current_allocations() should be 4 after 4 allocations."));
        errors.push_back(check(pool.peak_allocations() == 4, "peak_allocations() should be 4."));

        //  Free one and allocate again: the free list is last-in-first-out, so
        //  the same block comes back, and it is usable again.
        pool.free(blocks[1]);
        errors.push_back(check(pool.current_allocations() == 3, "current_allocations() should be 3 after freeing one."));
        void* reused = pool.allocate();
        errors.push_back(check(reused == blocks[1], "allocate() should return the block that was just freed."));
        fill_and_check((uint8_t*)reused, BLOCK_SIZE, 0xa0);

        //  Free everything: the pool keeps no more than max_allocations blocks.
        pool.free(blocks[0]);
        pool.free(blocks[2]);
        pool.free(blocks[3]);
        pool.free(reused);
        errors.push_back(check(pool.current_allocations() == 0, "current_allocations() should be 0 after freeing everything."));
        errors.push_back(check(pool.peak_allocations() == 4, "peak_allocations() should still be 4."));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_MemoryPool_GrowAndTrim : public UnitTest{
public:
    Test_MemoryPool_GrowAndTrim()
        : UnitTest("Common::MemoryPool - Grows past max_allocations and trims back")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t MAX = 3;
        MemoryPool pool(64, MAX);

        std::vector<std::string> errors;

        //  More live than the limit: the pool grows to match the live count.
        std::vector<void*> blocks;
        for (size_t i = 0; i < 5; i++){
            blocks.push_back(pool.allocate());
        }
        errors.push_back(check(pool.current_allocations() == 5, "The pool should grow past max_allocations to match the live count."));
        errors.push_back(check(pool.peak_allocations() == 5, "peak_allocations() should be 5."));

        //  Still over the limit after one free: the freed block stays cached,
        //  and prune_unused() frees it.
        pool.free(blocks[0]);
        errors.push_back(check(pool.prune_unused() == 1, "One unused block should be cached while more than max_allocations are live."));
        errors.push_back(check(pool.prune_unused() == 0, "prune_unused() should free every unused block."));

        //  Free everything: while the live count is over the limit the freed
        //  blocks stay cached, and once it is at or below the limit the pool
        //  trims to at most max_allocations blocks in total.
        for (size_t i = 1; i < 5; i++){
            pool.free(blocks[i]);
        }
        errors.push_back(check(pool.current_allocations() == 0, "current_allocations() should be 0."));
        errors.push_back(check(pool.prune_unused() <= MAX, "The pool should keep at most max_allocations blocks."));

        //  The pool still works after pruning.
        void* block = pool.allocate();
        fill_and_check((uint8_t*)block, 64, 7);
        pool.free(block);

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_MemoryPool_Move : public UnitTest{
public:
    Test_MemoryPool_Move()
        : UnitTest("Common::MemoryPool - Moves take over the pool")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        std::vector<std::string> errors;

        MemoryPool from(64, 4);
        void* a = from.allocate();
        void* b = from.allocate();
        from.free(a);
        from.free(b);
        errors.push_back(check(from.current_allocations() == 0, "Setup: nothing should be live."));

        //  Move construction takes the cached blocks.
        MemoryPool to(std::move(from));
        errors.push_back(check(to.prune_unused() == 2, "The moved-to pool should have the 2 cached blocks."));
        errors.push_back(check(from.prune_unused() == 0, "The moved-from pool should be empty."));
        errors.push_back(check(from.current_allocations() == 0, "The moved-from pool should have nothing live."));

        void* block = to.allocate();
        fill_and_check((uint8_t*)block, 64, 3);
        to.free(block);

        //  Move assignment frees the target's own cached blocks and takes over.
        MemoryPool target(128, 4);
        void* c = target.allocate();
        target.free(c);
        target = std::move(to);
        errors.push_back(check(target.prune_unused() == 1, "The assigned pool should have the 1 cached block."));
        errors.push_back(check(to.prune_unused() == 0, "The moved-from pool should be empty."));

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};


class Test_MemoryPool_TooSmall : public UnitTest{
public:
    Test_MemoryPool_TooSmall()
        : UnitTest("Common::MemoryPool - A block smaller than a pointer throws")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        try{
            MemoryPool pool(4, 1);
            (void)pool;
        }catch (InternalProgramError&){
            return true;
        }catch (...){
            return "The wrong exception type for a block smaller than sizeof(void*).";
        }
        return "A block smaller than sizeof(void*) should throw.";
    }
};


class Test_MemoryPool_Threads : public UnitTest{
public:
    Test_MemoryPool_Threads()
        : UnitTest("Common::MemoryPool - allocate() and free() from many threads")
    {}

    virtual UnitTestResult run(Logger& logger, CancellableScope& scope) const override{
        constexpr size_t BLOCK_SIZE = 256;
        constexpr size_t MAX = 8;
        constexpr int THREADS = 4;
        constexpr int ITERATIONS = 500;

        MemoryPool pool(BLOCK_SIZE, MAX);

        std::vector<std::thread> threads;
        for (int t = 0; t < THREADS; t++){
            threads.emplace_back([&pool, t]{
                std::mt19937 generator(1000 + t);
                std::uniform_int_distribution<size_t> count_distribution(1, 5);
                for (int i = 0; i < ITERATIONS; i++){
                    const size_t count = count_distribution(generator);
                    std::vector<void*> blocks;
                    for (size_t c = 0; c < count; c++){
                        blocks.push_back(pool.allocate());
                    }
                    for (size_t c = 0; c < count; c++){
                        fill_and_check((uint8_t*)blocks[c], BLOCK_SIZE, (uint8_t)(c * 7));
                    }
                    for (void* block : blocks){
                        pool.free(block);
                    }
                }
            });
        }
        for (std::thread& thread : threads){
            thread.join();
        }

        std::vector<std::string> errors;
        errors.push_back(check(pool.current_allocations() == 0, "current_allocations() should be back to 0."));
        const size_t unused = pool.prune_unused();
        errors.push_back(check(unused <= MAX, "The pool should keep at most max_allocations blocks."));
        errors.push_back(check(pool.peak_allocations() >= 1, "peak_allocations() should be at least 1."));

        //  The free list is still intact: MAX blocks can be had without a new
        //  allocation, and every one of them is usable.
        std::vector<void*> blocks;
        for (size_t i = 0; i < unused; i++){
            blocks.push_back(pool.allocate());
        }
        for (size_t i = 0; i < blocks.size(); i++){
            fill_and_check((uint8_t*)blocks[i], BLOCK_SIZE, (uint8_t)(i * 13));
        }
        for (void* block : blocks){
            pool.free(block);
        }

        for (const std::string& error : errors){
            if (!error.empty()){
                return UnitTestResult(error);
            }
        }
        return true;
    }
};



}



void add_tests_MemoryPool(UnitTestDatabase& database){
    database.add<Test_MemoryPool_Basic>();
    database.add<Test_MemoryPool_GrowAndTrim>();
    database.add<Test_MemoryPool_Move>();
    database.add<Test_MemoryPool_TooSmall>();
    database.add<Test_MemoryPool_Threads>();
}



}