#include "../support.h"

#ifdef WASM_TEST_MODULAR
#include "../../../src/exec/interpreter.h"
#endif

/* (module
     (type $box (struct (field i32)))
     (type $ii (func (param i32) (result i32)))
     (type $co (cont $ii))
     (type $zf (func (param i64 anyref) (result i32)))
     (type $zk (cont $zf))
     (type $rf (func (param anyref) (result i32)))
     (type $rk (cont $rf))
     (type $wf (func (param anyref i64) (result i32)))
     (type $wk (cont $wf))
     (type $lf (func (param i64) (result i32)))
     (type $lk (cont $lf))
     (import "h" "make" (func $make (param i32) (result anyref)))
     (import "h" "read" (func $read (param anyref) (result i32)))
     (import "h" "gc" (func $gc))
     (import "h" "yield" (func $yield (type $ii)))
     (import "h" "interrupt" (func $interrupt))
     (import "h" "raise" (func $raise (type $ii)))
     (tag $e (param i32))
     (tag $pair (param i32 anyref))
     (tag $triple (param i32 i64 f32))
     (tag $none)
     (tag $y (param i32) (result i32))
     (tag $z (param anyref) (result i64 anyref))
     (tag $w (param i32) (result anyref i64))
     (elem declare func $pile $asks $guarded $counts)
     (func (export "thrower") (type $ii) (throw $e (local.get 0)))
     (func $inc (type $ii) (i32.add (local.get 0) (i32.const 1)))
     (func $throw-pair (param $x i32) (param $r anyref) (throw $pair (local.get $x) (local.get $r)))
     (func (export "operands") (param $n i32) (result i32)
       (local $x i32) (local $w i64) (local $f f64) (local $r anyref) (local $a i32) (local $t i32) (local $how i32)
       (local.set $how (i32.and (local.get $n) (i32.const 3)))
       (local.set $x (i32.add (local.get $n) (i32.const 3)))
       (local.set $w (i64.const 0x100000005))
       (local.set $f (f64.convert_i32_s (local.get $n)))
       (local.set $r (call $make (local.get $n)))
       (local.get $x)
       (i32.const 7)
       (i32.add (local.get $x) (i32.const 11))
       (i32.mul (local.get $n) (i32.const 8))
       (i32.add (i32.add (local.get $x) (i32.mul (local.get $n) (i32.const 4))) (i32.const 5))
       (i32.wrap_i64 (local.get $w))
       (i32.trunc_f64_s (local.get $f))
       (local.get $r)
       (block $h (result i32 anyref)
         (block $e (result i32)
           (try_table (catch $pair $h) (catch $e $e)
             (local.set $x (i32.const 1000))
             (local.set $n (i32.const 2000))
             (local.set $w (i64.const 0))
             (local.set $f (f64.const 0))
             (local.set $r (call $make (i32.const 55)))
             (call $gc)
             (if (i32.eqz (local.get $how)) (then (throw $pair (i32.add (local.get $x) (i32.const 9)) (local.get $r))))
             (if (i32.eq (local.get $how) (i32.const 1)) (then (call $throw-pair (i32.mul (local.get $x) (i32.const 2)) (local.get $r))))
             (if (i32.eq (local.get $how) (i32.const 2)) (then (drop (call $raise (i32.add (local.get $n) (i32.const 1)))))))
           (local.get $n))
         (local.get $r))
       (local.set $a (call $read))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $t (call $read))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31)) (local.get $t)))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (i32.add (i32.mul (local.get $a) (i32.const 31)))
       (i32.add (local.get $x)))
     (func $leave (param $how i32) (param $n i32) (result i32)
       (block $out (result i32)
         try (result i32)
           (throw $pair (local.get $n) (call $make (local.get $n)))
         catch $pair
           (call $read)
           (i32.add)
           (local.set $n)
           (call $gc)
           (block $b3
             (block $b2
               (block $b1
                 (block $b0 (br_table $b0 $b1 $b2 $b3 (local.get $how)))
                 (br $out (local.get $n)))
               (return (i32.add (local.get $n) (i32.const 1))))
             (return_call $inc (i32.add (local.get $n) (i32.const 1))))
           (br_if $out (i32.add (local.get $n) (i32.const 3)) (i32.eq (local.get $how) (i32.const 3)))
           (drop)
           try
             (drop (call $raise (i32.const 5)))
           catch $e
             (local.set $n (i32.add (local.get $n)))
             (call $gc)
             (if (i32.eq (local.get $how) (i32.const 4)) (then rethrow 2))
             (if (i32.eq (local.get $how) (i32.const 5)) (then rethrow 1))
           end
           (if (i32.eq (local.get $how) (i32.const 6)) (then rethrow 1))
           (local.get $n)
         end))
     (func (export "leaves") (param $arg i32) (result i32)
       try (result i32)
         (call $leave (i32.and (local.get $arg) (i32.const 15)) (i32.shr_u (local.get $arg) (i32.const 4)))
       catch $pair
         (call $read)
         (i32.mul)
       catch $e
         (i32.add (i32.const 500))
       end)
     (func (export "clauses") (param $n i32) (result i32)
       try (result i32)
         try (result i32)
           (if (i32.eq (local.get $n) (i32.const 0)) (then (throw $e (i32.const 1))))
           (if (i32.eq (local.get $n) (i32.const 1)) (then (throw $none)))
           (if (i32.eq (local.get $n) (i32.const 2)) (then (throw $pair (i32.const 2) (ref.null any))))
           try
             (if (i32.eq (local.get $n) (i32.const 3)) (then (throw $none)))
           delegate 1
           (i32.const 100)
         catch $e
           (drop)
           try (result i32)
             (throw $none)
           catch $none
             (i32.const 10)
           end
         catch $none
           try (result i32)
             try (result i32)
               (throw $e (i32.const 20))
             delegate 1
           catch_all
             (i32.const -1)
           end
         end
       catch $e
         (i32.add (i32.const 1000))
       catch $pair
         (drop)
         (i32.add (i32.const 2000))
       catch_all
         (i32.const 3000)
       end)
     (func (export "to-loop") (param $n i32) (result i32) (local $a i32)
       (local.get $n)
       (loop $l (param i32)
         (local.set $n)
         (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 3)) (local.get $n)))
         (if (i32.gt_s (local.get $n) (i32.const 0))
           (then
             (try_table (catch $e $l)
               (call $interrupt)
               (throw $e (i32.sub (local.get $n) (i32.const 1)))))))
       (local.get $a))
     (func $returns (param i32) (result i32 i64 f32)
       (try_table (catch $triple 0)
         (throw $triple (local.get 0) (i64.const -7) (f32.const 1.5)))
       (unreachable))
     (func (export "to-return") (param i32) (result i32)
       (call $returns (local.get 0))
       (i32.trunc_f32_s (f32.mul (f32.const 4)))
       (i32.mul (i32.const 100))
       (local.set 0)
       (i32.wrap_i64)
       (i32.add)
       (i32.add (local.get 0)))
     (func $pile (type $ii) (local $x i32) (local $r anyref) (local $a i32) (local $t i32)
       (local.set $x (i32.mul (local.get 0) (i32.const 5)))
       (local.set $r (call $make (local.get $x)))
       (local.get $x)
       (i32.const 9)
       (i32.add (local.get $x) (i32.const 4))
       (local.get $r)
       (i32.add (local.get 0) (i32.mul (local.get $x) (i32.const 8)))
       (suspend $y (i32.add (local.get $x) (i32.const 1)))
       (local.set $x)
       (local.set $r (call $make (i32.const 3)))
       (local.set $a (i32.mul (local.get $x) (i32.const 31)))
       (local.set $a (i32.mul (i32.add (local.get $a)) (i32.const 31)))
       (local.set $t (call $read))
       (local.set $a (i32.add (local.get $a) (local.get $t)))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 31))))
       (i32.add (i32.mul (local.get $a) (i32.const 31))))
     (func (export "suspends") (param $n i32) (result i32) (local $x i32) (local $k (ref null $co)) (local $r anyref)
       (local.set $x (i32.add (local.get $n) (i32.const 2)))
       (local.get $x)
       (i32.const 6)
       (i32.add (local.get $x) (i32.const 13))
       (call $make (local.get $x))
       (i32.mul (local.get $x) (i32.const 4))
       (block $on (result i32 (ref $co))
         (resume $co (on $y $on) (local.get $n) (cont.new $co (ref.func $pile)))
         (unreachable))
       (local.set $k)
       (call $gc)
       (local.set $x)
       (resume $co (call $yield (local.get $x)) (local.get $k))
       (i32.add)
       (local.set $x)
       (call $read)
       (i32.add (local.get $x))
       (i32.add)
       (i32.mul)
       (i32.add))
     (func $asks (type $ii) (local $l i64) (local $r anyref)
       (call $make (i32.const 70))
       (suspend $z (call $make (local.get 0)))
       (local.set $r)
       (local.set $l)
       (suspend $w (i32.add (call $read (local.get $r)) (i32.wrap_i64 (local.get $l))))
       (local.set $l)
       (local.set 0 (i32.add (call $read) (i32.wrap_i64 (local.get $l))))
       (i32.mul (call $read) (local.get 0))
       (i32.add (i32.const 100000)))
     (func (export "binds") (param $n i32) (result i32) (local $z (ref null $zk)) (local $w (ref null $wk)) (local $rk (ref null $rk))
       (local $lk (ref null $lk)) (local $r anyref)
       (block $on-z (result anyref (ref $zk))
         (resume $co (on $z $on-z) (local.get $n) (cont.new $co (ref.func $asks)))
         (return))
       (local.set $z)
       (local.set $r)
       (local.set $rk (cont.bind $zk $rk (i64.const 0x700000011) (local.get $z)))
       (call $gc)
       (block $on-w (result i32 (ref $wk))
         (resume $rk (on $w $on-w) (local.get $r) (local.get $rk))
         (return))
       (local.set $w)
       (local.set $n)
       (local.set $r (ref.null any))
       (local.set $lk (cont.bind $wk $lk (call $make (local.get $n)) (local.get $w)))
       (call $gc)
       (resume $lk (i64.const 2) (local.get $lk)))
     (func $guarded (type $ii) (local $r anyref)
       (local.set $r (call $make (i32.const 8)))
       try (result i32)
         try (result i32)
           (suspend $y (local.get 0))
         catch $pair
           (call $read)
           (i32.add)
           (call $gc)
           (drop (suspend $y))
           rethrow 0
         end
       catch $pair
         (call $read)
         (i32.mul)
         (i32.add (call $read (local.get $r)))
       end)
     (func (export "throws-in") (param $n i32) (result i32) (local $k (ref null $co))
       (block $on (result i32 (ref $co))
         (resume $co (on $y $on) (local.get $n) (cont.new $co (ref.func $guarded)))
         (return))
       (local.set $k)
       (local.set $n)
       (block $on2 (result i32 (ref $co))
         (resume_throw $co $pair (on $y $on2) (local.get $n) (call $make (i32.const 9)) (local.get $k))
         (return))
       (local.set $k)
       (local.set $n)
       (i32.add (local.get $n) (resume $co (i32.const 0) (local.get $k))))
     (func $counts (type $ii)
       (loop $l
         (call $interrupt)
         (local.set 0 (suspend $y (local.get 0)))
         (br_if $l (i32.gt_s (local.get 0) (i32.const 0))))
       (i32.const 1000))
     (func (export "handles-in-loop") (param $n i32) (result i32) (local $k (ref null $co)) (local $a i32)
       (block $first (result i32 (ref $co))
         (resume $co (on $y $first) (local.get $n) (cont.new $co (ref.func $counts)))
         (return))
       (loop $l (param i32 (ref $co))
         (local.set $k)
         (local.set $n)
         (local.set $a (i32.add (i32.mul (local.get $a) (i32.const 3)) (local.get $n)))
         (resume $co (on $y $l) (i32.sub (local.get $n) (i32.const 1)) (local.get $k))
         (local.set $a (i32.add (local.get $a))))
       (local.get $a))
     (func (export "handles-outside-catch") (param $n i32) (result i32) (local $k (ref null $co))
       (block $on (result i32 (ref $co))
         try (result i32)
           (throw $pair (local.get $n) (call $make (i32.const 4)))
         catch $pair
           (drop)
           (local.set $n)
           (if (i32.gt_s (local.get $n) (i32.const 100)) (then rethrow 1))
           (resume $co (on $y $on) (local.get $n) (cont.new $co (ref.func $pile)))
         end
         (return))
       (local.set $k)
       (local.set $n)
       (call $gc)
       (i32.add (local.get $n) (resume $co (i32.const 1) (local.get $k))))) */
static const uint8_t wasm_test_unwind_sections[] = {
    0x01, 0x77, 0x19, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x5D, 0x01, 0x60, 0x02, 0x7E, 0x6E, 0x01,
    0x7F, 0x5D, 0x03, 0x60, 0x01, 0x6E, 0x01, 0x7F, 0x5D, 0x05, 0x60, 0x02, 0x6E, 0x7E, 0x01, 0x7F, 0x5D, 0x07, 0x60,
    0x01, 0x7E, 0x01, 0x7F, 0x5D, 0x09, 0x60, 0x01, 0x7F, 0x01, 0x6E, 0x60, 0x00, 0x00, 0x60, 0x01, 0x7F, 0x00, 0x60,
    0x02, 0x7F, 0x6E, 0x00, 0x60, 0x03, 0x7F, 0x7E, 0x7D, 0x00, 0x60, 0x01, 0x6E, 0x02, 0x7E, 0x6E, 0x60, 0x01, 0x7F,
    0x02, 0x6E, 0x7E, 0x60, 0x00, 0x02, 0x7F, 0x6E, 0x60, 0x02, 0x7F, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x7F, 0x03, 0x7F,
    0x7E, 0x7D, 0x60, 0x00, 0x02, 0x7F, 0x64, 0x02, 0x60, 0x00, 0x02, 0x6E, 0x64, 0x04, 0x60, 0x00, 0x02, 0x7F, 0x64,
    0x08, 0x60, 0x02, 0x7F, 0x64, 0x02, 0x00, 0x02, 0x3C, 0x06, 0x01, 0x68, 0x04, 0x6D, 0x61, 0x6B, 0x65, 0x00, 0x0B,
    0x01, 0x68, 0x04, 0x72, 0x65, 0x61, 0x64, 0x00, 0x05, 0x01, 0x68, 0x02, 0x67, 0x63, 0x00, 0x0C, 0x01, 0x68, 0x05,
    0x79, 0x69, 0x65, 0x6C, 0x64, 0x00, 0x01, 0x01, 0x68, 0x09, 0x69, 0x6E, 0x74, 0x65, 0x72, 0x72, 0x75, 0x70, 0x74,
    0x00, 0x0C, 0x01, 0x68, 0x05, 0x72, 0x61, 0x69, 0x73, 0x65, 0x00, 0x01, 0x03, 0x14, 0x13, 0x01, 0x01, 0x0E, 0x01,
    0x13, 0x01, 0x01, 0x01, 0x14, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x0D, 0x0F, 0x07, 0x00,
    0x0D, 0x00, 0x0E, 0x00, 0x0F, 0x00, 0x0C, 0x00, 0x01, 0x00, 0x10, 0x00, 0x11, 0x07, 0x88, 0x01, 0x0B, 0x07, 0x74,
    0x68, 0x72, 0x6F, 0x77, 0x65, 0x72, 0x00, 0x06, 0x08, 0x6F, 0x70, 0x65, 0x72, 0x61, 0x6E, 0x64, 0x73, 0x00, 0x09,
    0x06, 0x6C, 0x65, 0x61, 0x76, 0x65, 0x73, 0x00, 0x0B, 0x07, 0x63, 0x6C, 0x61, 0x75, 0x73, 0x65, 0x73, 0x00, 0x0C,
    0x07, 0x74, 0x6F, 0x2D, 0x6C, 0x6F, 0x6F, 0x70, 0x00, 0x0D, 0x09, 0x74, 0x6F, 0x2D, 0x72, 0x65, 0x74, 0x75, 0x72,
    0x6E, 0x00, 0x0F, 0x08, 0x73, 0x75, 0x73, 0x70, 0x65, 0x6E, 0x64, 0x73, 0x00, 0x11, 0x05, 0x62, 0x69, 0x6E, 0x64,
    0x73, 0x00, 0x13, 0x09, 0x74, 0x68, 0x72, 0x6F, 0x77, 0x73, 0x2D, 0x69, 0x6E, 0x00, 0x15, 0x0F, 0x68, 0x61, 0x6E,
    0x64, 0x6C, 0x65, 0x73, 0x2D, 0x69, 0x6E, 0x2D, 0x6C, 0x6F, 0x6F, 0x70, 0x00, 0x17, 0x15, 0x68, 0x61, 0x6E, 0x64,
    0x6C, 0x65, 0x73, 0x2D, 0x6F, 0x75, 0x74, 0x73, 0x69, 0x64, 0x65, 0x2D, 0x63, 0x61, 0x74, 0x63, 0x68, 0x00, 0x18,
    0x09, 0x08, 0x01, 0x03, 0x00, 0x04, 0x10, 0x12, 0x14, 0x16, 0x0A, 0xC9, 0x09, 0x13, 0x06, 0x00, 0x20, 0x00, 0x08,
    0x00, 0x0B, 0x07, 0x00, 0x20, 0x00, 0x41, 0x01, 0x6A, 0x0B, 0x08, 0x00, 0x20, 0x00, 0x20, 0x01, 0x08, 0x01, 0x0B,
    0x86, 0x02, 0x05, 0x01, 0x7F, 0x01, 0x7E, 0x01, 0x7C, 0x01, 0x6E, 0x03, 0x7F, 0x20, 0x00, 0x41, 0x03, 0x71, 0x21,
    0x07, 0x20, 0x00, 0x41, 0x03, 0x6A, 0x21, 0x01, 0x42, 0x85, 0x80, 0x80, 0x80, 0x10, 0x21, 0x02, 0x20, 0x00, 0xB7,
    0x21, 0x03, 0x20, 0x00, 0x10, 0x00, 0x21, 0x04, 0x20, 0x01, 0x41, 0x07, 0x20, 0x01, 0x41, 0x0B, 0x6A, 0x20, 0x00,
    0x41, 0x08, 0x6C, 0x20, 0x01, 0x20, 0x00, 0x41, 0x04, 0x6C, 0x6A, 0x41, 0x05, 0x6A, 0x20, 0x02, 0xA7, 0x20, 0x03,
    0xAA, 0x20, 0x04, 0x02, 0x12, 0x02, 0x7F, 0x1F, 0x40, 0x02, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x41, 0xE8, 0x07,
    0x21, 0x01, 0x41, 0xD0, 0x0F, 0x21, 0x00, 0x42, 0x00, 0x21, 0x02, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x21, 0x03, 0x41, 0x37, 0x10, 0x00, 0x21, 0x04, 0x10, 0x02, 0x20, 0x07, 0x45, 0x04, 0x40, 0x20, 0x01, 0x41,
    0x09, 0x6A, 0x20, 0x04, 0x08, 0x01, 0x0B, 0x20, 0x07, 0x41, 0x01, 0x46, 0x04, 0x40, 0x20, 0x01, 0x41, 0x02, 0x6C,
    0x20, 0x04, 0x10, 0x08, 0x0B, 0x20, 0x07, 0x41, 0x02, 0x46, 0x04, 0x40, 0x20, 0x00, 0x41, 0x01, 0x6A, 0x10, 0x05,
    0x1A, 0x0B, 0x0B, 0x20, 0x00, 0x0B, 0x20, 0x04, 0x0B, 0x10, 0x01, 0x21, 0x05, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x6A,
    0x21, 0x05, 0x10, 0x01, 0x21, 0x06, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x20, 0x06, 0x6A, 0x21, 0x05, 0x20, 0x05, 0x41,
    0x1F, 0x6C, 0x6A, 0x21, 0x05, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x6A, 0x21, 0x05, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x6A,
    0x21, 0x05, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x6A, 0x21, 0x05, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x6A, 0x21, 0x05, 0x20,
    0x05, 0x41, 0x1F, 0x6C, 0x6A, 0x21, 0x05, 0x20, 0x05, 0x41, 0x1F, 0x6C, 0x6A, 0x20, 0x01, 0x6A, 0x0B, 0x7C, 0x00,
    0x02, 0x7F, 0x06, 0x7F, 0x20, 0x01, 0x20, 0x01, 0x10, 0x00, 0x08, 0x01, 0x07, 0x01, 0x10, 0x01, 0x6A, 0x21, 0x01,
    0x10, 0x02, 0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x20, 0x00, 0x0E, 0x03, 0x00, 0x01, 0x02, 0x03, 0x0B,
    0x20, 0x01, 0x0C, 0x04, 0x0B, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x0F, 0x0B, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x12, 0x07,
    0x0B, 0x20, 0x01, 0x41, 0x03, 0x6A, 0x20, 0x00, 0x41, 0x03, 0x46, 0x0D, 0x01, 0x1A, 0x06, 0x40, 0x41, 0x05, 0x10,
    0x05, 0x1A, 0x07, 0x00, 0x20, 0x01, 0x6A, 0x21, 0x01, 0x10, 0x02, 0x20, 0x00, 0x41, 0x04, 0x46, 0x04, 0x40, 0x09,
    0x02, 0x0B, 0x20, 0x00, 0x41, 0x05, 0x46, 0x04, 0x40, 0x09, 0x01, 0x0B, 0x0B, 0x20, 0x00, 0x41, 0x06, 0x46, 0x04,
    0x40, 0x09, 0x01, 0x0B, 0x20, 0x01, 0x0B, 0x0B, 0x0B, 0x1C, 0x00, 0x06, 0x7F, 0x20, 0x00, 0x41, 0x0F, 0x71, 0x20,
    0x00, 0x41, 0x04, 0x76, 0x10, 0x0A, 0x07, 0x01, 0x10, 0x01, 0x6C, 0x07, 0x00, 0x41, 0xF4, 0x03, 0x6A, 0x0B, 0x0B,
    0x6A, 0x00, 0x06, 0x7F, 0x06, 0x7F, 0x20, 0x00, 0x41, 0x00, 0x46, 0x04, 0x40, 0x41, 0x01, 0x08, 0x00, 0x0B, 0x20,
    0x00, 0x41, 0x01, 0x46, 0x04, 0x40, 0x08, 0x03, 0x0B, 0x20, 0x00, 0x41, 0x02, 0x46, 0x04, 0x40, 0x41, 0x02, 0xD0,
    0x6E, 0x08, 0x01, 0x0B, 0x06, 0x40, 0x20, 0x00, 0x41, 0x03, 0x46, 0x04, 0x40, 0x08, 0x03, 0x0B, 0x18, 0x01, 0x41,
    0xE4, 0x00, 0x07, 0x00, 0x1A, 0x06, 0x7F, 0x08, 0x03, 0x07, 0x03, 0x41, 0x0A, 0x0B, 0x07, 0x03, 0x06, 0x7F, 0x06,
    0x7F, 0x41, 0x14, 0x08, 0x00, 0x18, 0x01, 0x19, 0x41, 0x7F, 0x0B, 0x0B, 0x07, 0x00, 0x41, 0xE8, 0x07, 0x6A, 0x07,
    0x01, 0x1A, 0x41, 0xD0, 0x0F, 0x6A, 0x19, 0x41, 0xB8, 0x17, 0x0B, 0x0B, 0x2F, 0x01, 0x01, 0x7F, 0x20, 0x00, 0x03,
    0x0D, 0x21, 0x00, 0x20, 0x01, 0x41, 0x03, 0x6C, 0x20, 0x00, 0x6A, 0x21, 0x01, 0x20, 0x00, 0x41, 0x00, 0x4A, 0x04,
    0x40, 0x1F, 0x40, 0x01, 0x00, 0x00, 0x01, 0x10, 0x04, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x08, 0x00, 0x0B, 0x0B, 0x0B,
    0x20, 0x01, 0x0B, 0x15, 0x00, 0x1F, 0x40, 0x01, 0x00, 0x02, 0x00, 0x20, 0x00, 0x42, 0x79, 0x43, 0x00, 0x00, 0xC0,
    0x3F, 0x08, 0x02, 0x0B, 0x00, 0x0B, 0x18, 0x00, 0x20, 0x00, 0x10, 0x0E, 0x43, 0x00, 0x00, 0x80, 0x40, 0x94, 0xA8,
    0x41, 0xE4, 0x00, 0x6C, 0x21, 0x00, 0xA7, 0x6A, 0x20, 0x00, 0x6A, 0x0B, 0x67, 0x03, 0x01, 0x7F, 0x01, 0x6E, 0x02,
    0x7F, 0x20, 0x00, 0x41, 0x05, 0x6C, 0x21, 0x01, 0x20, 0x01, 0x10, 0x00, 0x21, 0x02, 0x20, 0x01, 0x41, 0x09, 0x20,
    0x01, 0x41, 0x04, 0x6A, 0x20, 0x02, 0x20, 0x00, 0x20, 0x01, 0x41, 0x08, 0x6C, 0x6A, 0x20, 0x01, 0x41, 0x01, 0x6A,
    0xE2, 0x04, 0x21, 0x01, 0x41, 0x03, 0x10, 0x00, 0x21, 0x02, 0x20, 0x01, 0x41, 0x1F, 0x6C, 0x21, 0x03, 0x20, 0x03,
    0x6A, 0x41, 0x1F, 0x6C, 0x21, 0x03, 0x10, 0x01, 0x21, 0x04, 0x20, 0x03, 0x20, 0x04, 0x6A, 0x21, 0x03, 0x20, 0x03,
    0x41, 0x1F, 0x6C, 0x6A, 0x21, 0x03, 0x20, 0x03, 0x41, 0x1F, 0x6C, 0x6A, 0x21, 0x03, 0x20, 0x03, 0x41, 0x1F, 0x6C,
    0x6A, 0x0B, 0x4C, 0x03, 0x01, 0x7F, 0x01, 0x63, 0x02, 0x01, 0x6E, 0x20, 0x00, 0x41, 0x02, 0x6A, 0x21, 0x01, 0x20,
    0x01, 0x41, 0x06, 0x20, 0x01, 0x41, 0x0D, 0x6A, 0x20, 0x01, 0x10, 0x00, 0x20, 0x01, 0x41, 0x04, 0x6C, 0x02, 0x15,
    0x20, 0x00, 0xD2, 0x10, 0xE0, 0x02, 0xE3, 0x02, 0x01, 0x00, 0x04, 0x00, 0x00, 0x0B, 0x21, 0x02, 0x10, 0x02, 0x21,
    0x01, 0x20, 0x01, 0x10, 0x03, 0x20, 0x02, 0xE3, 0x02, 0x00, 0x6A, 0x21, 0x01, 0x10, 0x01, 0x20, 0x01, 0x6A, 0x6A,
    0x6C, 0x6A, 0x0B, 0x33, 0x02, 0x01, 0x7E, 0x01, 0x6E, 0x41, 0xC6, 0x00, 0x10, 0x00, 0x20, 0x00, 0x10, 0x00, 0xE2,
    0x05, 0x21, 0x02, 0x21, 0x01, 0x20, 0x02, 0x10, 0x01, 0x20, 0x01, 0xA7, 0x6A, 0xE2, 0x06, 0x21, 0x01, 0x10, 0x01,
    0x20, 0x01, 0xA7, 0x6A, 0x21, 0x00, 0x10, 0x01, 0x20, 0x00, 0x6C, 0x41, 0xA0, 0x8D, 0x06, 0x6A, 0x0B, 0x5E, 0x05,
    0x01, 0x63, 0x04, 0x01, 0x63, 0x08, 0x01, 0x63, 0x06, 0x01, 0x63, 0x0A, 0x01, 0x6E, 0x02, 0x16, 0x20, 0x00, 0xD2,
    0x12, 0xE0, 0x02, 0xE3, 0x02, 0x01, 0x00, 0x05, 0x00, 0x0F, 0x0B, 0x21, 0x01, 0x21, 0x05, 0x42, 0x91, 0x80, 0x80,
    0x80, 0xF0, 0x00, 0x20, 0x01, 0xE1, 0x04, 0x06, 0x21, 0x03, 0x10, 0x02, 0x02, 0x17, 0x20, 0x05, 0x20, 0x03, 0xE3,
    0x06, 0x01, 0x00, 0x06, 0x00, 0x0F, 0x0B, 0x21, 0x02, 0x21, 0x00, 0xD0, 0x6E, 0x21, 0x05, 0x20, 0x00, 0x10, 0x00,
    0x20, 0x02, 0xE1, 0x08, 0x0A, 0x21, 0x04, 0x10, 0x02, 0x42, 0x02, 0x20, 0x04, 0xE3, 0x0A, 0x00, 0x0B, 0x2A, 0x01,
    0x01, 0x6E, 0x41, 0x08, 0x10, 0x00, 0x21, 0x01, 0x06, 0x7F, 0x06, 0x7F, 0x20, 0x00, 0xE2, 0x04, 0x07, 0x01, 0x10,
    0x01, 0x6A, 0x10, 0x02, 0xE2, 0x04, 0x1A, 0x09, 0x00, 0x0B, 0x07, 0x01, 0x10, 0x01, 0x6C, 0x20, 0x01, 0x10, 0x01,
    0x6A, 0x0B, 0x0B, 0x3A, 0x01, 0x01, 0x63, 0x02, 0x02, 0x15, 0x20, 0x00, 0xD2, 0x14, 0xE0, 0x02, 0xE3, 0x02, 0x01,
    0x00, 0x04, 0x00, 0x0F, 0x0B, 0x21, 0x01, 0x21, 0x00, 0x02, 0x15, 0x20, 0x00, 0x41, 0x09, 0x10, 0x00, 0x20, 0x01,
    0xE4, 0x02, 0x01, 0x01, 0x00, 0x04, 0x00, 0x0F, 0x0B, 0x21, 0x01, 0x21, 0x00, 0x20, 0x00, 0x41, 0x00, 0x20, 0x01,
    0xE3, 0x02, 0x00, 0x6A, 0x0B, 0x17, 0x00, 0x03, 0x40, 0x10, 0x04, 0x20, 0x00, 0xE2, 0x04, 0x21, 0x00, 0x20, 0x00,
    0x41, 0x00, 0x4A, 0x0D, 0x00, 0x0B, 0x41, 0xE8, 0x07, 0x0B, 0x3C, 0x02, 0x01, 0x63, 0x02, 0x01, 0x7F, 0x02, 0x15,
    0x20, 0x00, 0xD2, 0x16, 0xE0, 0x02, 0xE3, 0x02, 0x01, 0x00, 0x04, 0x00, 0x0F, 0x0B, 0x03, 0x18, 0x21, 0x01, 0x21,
    0x00, 0x20, 0x02, 0x41, 0x03, 0x6C, 0x20, 0x00, 0x6A, 0x21, 0x02, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x20, 0x01, 0xE3,
    0x02, 0x01, 0x00, 0x04, 0x00, 0x20, 0x02, 0x6A, 0x21, 0x02, 0x0B, 0x20, 0x02, 0x0B, 0x40, 0x01, 0x01, 0x63, 0x02,
    0x02, 0x15, 0x06, 0x7F, 0x20, 0x00, 0x41, 0x04, 0x10, 0x00, 0x08, 0x01, 0x07, 0x01, 0x1A, 0x21, 0x00, 0x20, 0x00,
    0x41, 0xE4, 0x00, 0x4A, 0x04, 0x40, 0x09, 0x01, 0x0B, 0x20, 0x00, 0xD2, 0x10, 0xE0, 0x02, 0xE3, 0x02, 0x01, 0x00,
    0x04, 0x01, 0x0B, 0x0F, 0x0B, 0x21, 0x01, 0x21, 0x00, 0x10, 0x02, 0x20, 0x00, 0x41, 0x01, 0x20, 0x01, 0xE3, 0x02,
    0x00, 0x6A, 0x0B,
};

/* Here PAD stands for 65600 locals of type i64.
   (module
     (type $box (struct (field i32)))
     (type $ii (func (param i32) (result i32)))
     (type $co (cont $ii))
     (import "h" "make" (func $make (param i32) (result anyref)))
     (import "h" "read" (func $read (param anyref) (result i32)))
     (import "h" "gc" (func $gc))
     (tag $pair (param i32 anyref))
     (tag $y (param i32) (result i32))
     (elem declare func $suspends)
     (func $throws (param i32 anyref) (throw $pair (local.get 0) (local.get 1)))
     (func $suspends (type $ii) PAD (local $x i32) (local $r anyref)
       (local.set $x (i32.add (local.get 0) (i32.const 5)))
       (local.set $r (call $make (local.get $x)))
       (i32.add (local.get $x) (i32.const 1))
       (local.get $r)
       (local.get $x)
       (local.set $x (suspend $y (i32.mul (local.get $x) (i32.const 3))))
       (local.set 0 (i32.add (local.get $x)))
       (call $read)
       (i32.add)
       (i32.add (local.get 0)))
     (func (export "wide") (param $n i32) (result i32) PAD (local $x i32) (local $r anyref) (local $k (ref null $co)) (local $q exnref)
       (local.set $x (i32.add (local.get $n) (i32.const 3)))
       (local.set $r (call $make (local.get $x)))
       (local.get $x)
       (i32.add (local.get $x) (i32.const 11))
       (local.get $r)
       try (result i32)
         try (result i32)
           (throw $pair (i32.mul (local.get $x) (i32.const 2)) (local.get $r))
         catch $pair
           (call $read)
           (i32.add)
           (local.set $x)
           (call $gc)
           rethrow 0
         end
       catch $pair
         (call $read)
         (i32.mul)
         (i32.add (local.get $x))
       end
       (local.set $n)
       (block $h (result i32 anyref exnref)
         (try_table (catch_ref $pair $h) (call $throws (local.get $n) (call $make (i32.const 6))))
         (unreachable))
       (local.set $q)
       (drop)
       (drop)
       (call $gc)
       (block $h (result i32 anyref)
         (try_table (catch $pair $h) (throw_ref (local.get $q)))
         (unreachable))
       (call $read)
       (i32.add)
       (local.set $n)
       (block $on (result i32 (ref $co))
         (resume $co (on $y $on) (local.get $x) (cont.new $co (ref.func $suspends)))
         (unreachable))
       (local.set $k)
       (local.set $x)
       (call $gc)
       (resume $co (i32.const 4) (local.get $k))
       (i32.add (local.get $x))
       (i32.add (local.get $n))
       (local.set $n)
       (call $read)
       (i32.add)
       (i32.mul)
       (i32.add (local.get $n)))) */
static const uint8_t wasm_test_unwind_wide_sections[] = {
    0x01, 0x2F, 0x0A, 0x5F, 0x01, 0x7F, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x5D, 0x01, 0x60, 0x01, 0x7F, 0x01, 0x6E,
    0x60, 0x01, 0x6E, 0x01, 0x7F, 0x60, 0x00, 0x00, 0x60, 0x02, 0x7F, 0x6E, 0x00, 0x60, 0x00, 0x03, 0x7F, 0x6E, 0x69,
    0x60, 0x00, 0x02, 0x7F, 0x6E, 0x60, 0x00, 0x02, 0x7F, 0x64, 0x02, 0x02, 0x1A, 0x03, 0x01, 0x68, 0x04, 0x6D, 0x61,
    0x6B, 0x65, 0x00, 0x03, 0x01, 0x68, 0x04, 0x72, 0x65, 0x61, 0x64, 0x00, 0x04, 0x01, 0x68, 0x02, 0x67, 0x63, 0x00,
    0x05, 0x03, 0x04, 0x03, 0x06, 0x01, 0x01, 0x0D, 0x05, 0x02, 0x00, 0x06, 0x00, 0x01, 0x07, 0x08, 0x01, 0x04, 0x77,
    0x69, 0x64, 0x65, 0x00, 0x05, 0x09, 0x05, 0x01, 0x03, 0x00, 0x01, 0x04, 0x0A, 0x96, 0x02, 0x03, 0x08, 0x00, 0x20,
    0x00, 0x20, 0x01, 0x08, 0x00, 0x0B, 0x46, 0x03, 0xC0, 0x80, 0x04, 0x7E, 0x01, 0x7F, 0x01, 0x6E, 0x20, 0x00, 0x41,
    0x05, 0x6A, 0x21, 0xC1, 0x80, 0x04, 0x20, 0xC1, 0x80, 0x04, 0x10, 0x00, 0x21, 0xC2, 0x80, 0x04, 0x20, 0xC1, 0x80,
    0x04, 0x41, 0x01, 0x6A, 0x20, 0xC2, 0x80, 0x04, 0x20, 0xC1, 0x80, 0x04, 0x20, 0xC1, 0x80, 0x04, 0x41, 0x03, 0x6C,
    0xE2, 0x01, 0x21, 0xC1, 0x80, 0x04, 0x20, 0xC1, 0x80, 0x04, 0x6A, 0x21, 0x00, 0x10, 0x01, 0x6A, 0x20, 0x00, 0x6A,
    0x0B, 0xC3, 0x01, 0x05, 0xC0, 0x80, 0x04, 0x7E, 0x01, 0x7F, 0x01, 0x6E, 0x01, 0x63, 0x02, 0x01, 0x69, 0x20, 0x00,
    0x41, 0x03, 0x6A, 0x21, 0xC1, 0x80, 0x04, 0x20, 0xC1, 0x80, 0x04, 0x10, 0x00, 0x21, 0xC2, 0x80, 0x04, 0x20, 0xC1,
    0x80, 0x04, 0x20, 0xC1, 0x80, 0x04, 0x41, 0x0B, 0x6A, 0x20, 0xC2, 0x80, 0x04, 0x06, 0x7F, 0x06, 0x7F, 0x20, 0xC1,
    0x80, 0x04, 0x41, 0x02, 0x6C, 0x20, 0xC2, 0x80, 0x04, 0x08, 0x00, 0x07, 0x00, 0x10, 0x01, 0x6A, 0x21, 0xC1, 0x80,
    0x04, 0x10, 0x02, 0x09, 0x00, 0x0B, 0x07, 0x00, 0x10, 0x01, 0x6C, 0x20, 0xC1, 0x80, 0x04, 0x6A, 0x0B, 0x21, 0x00,
    0x02, 0x07, 0x1F, 0x40, 0x01, 0x01, 0x00, 0x00, 0x20, 0x00, 0x41, 0x06, 0x10, 0x00, 0x10, 0x03, 0x0B, 0x00, 0x0B,
    0x21, 0xC4, 0x80, 0x04, 0x1A, 0x1A, 0x10, 0x02, 0x02, 0x08, 0x1F, 0x40, 0x01, 0x00, 0x00, 0x00, 0x20, 0xC4, 0x80,
    0x04, 0x0A, 0x0B, 0x00, 0x0B, 0x10, 0x01, 0x6A, 0x21, 0x00, 0x02, 0x09, 0x20, 0xC1, 0x80, 0x04, 0xD2, 0x04, 0xE0,
    0x02, 0xE3, 0x02, 0x01, 0x00, 0x01, 0x00, 0x00, 0x0B, 0x21, 0xC3, 0x80, 0x04, 0x21, 0xC1, 0x80, 0x04, 0x10, 0x02,
    0x41, 0x04, 0x20, 0xC3, 0x80, 0x04, 0xE3, 0x02, 0x00, 0x20, 0xC1, 0x80, 0x04, 0x6A, 0x20, 0x00, 0x6A, 0x21, 0x00,
    0x10, 0x01, 0x6A, 0x6C, 0x20, 0x00, 0x6A, 0x0B,
};

/* What the host functions of the modules do beyond their results. */
typedef struct wasm_test_unwind_host_t {
    int stops;      /* yield and interrupt the call where that can suspend it */
    int32_t answer; /* result of the call that yielded */
} wasm_test_unwind_host_t;

static wasm_error_t wasm_test_unwind_make(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                          wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)num_args;
    (void)num_results;
    (void)userdata;
    return wasm_struct_new(mod, 0, args, 1, &results[0]);
}

static wasm_error_t wasm_test_unwind_read(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                          wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)num_args;
    (void)num_results;
    (void)userdata;
    return wasm_struct_get_field(mod, args[0], 0, &results[0]);
}

static wasm_error_t wasm_test_unwind_gc(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                        wasm_value_t* results, uint32_t num_results, void* userdata) {
    (void)args;
    (void)num_args;
    (void)results;
    (void)num_results;
    (void)userdata;
    wasm_gc_collect(wasm_module_runtime(mod));
    return WASM_OK;
}

static wasm_error_t wasm_test_unwind_yield(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                           wasm_value_t* results, uint32_t num_results, void* userdata) {
    wasm_test_unwind_host_t* host = (wasm_test_unwind_host_t*)userdata;

    (void)mod;
    (void)num_args;
    (void)num_results;
    host->answer = args[0].of.i32 * 2;
    results[0] = wasm_i32(host->answer);
    return host->stops ? WASM_YIELD : WASM_OK;
}

static wasm_error_t wasm_test_unwind_interrupt(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                               wasm_value_t* results, uint32_t num_results, void* userdata) {
    const wasm_test_unwind_host_t* host = (const wasm_test_unwind_host_t*)userdata;

    (void)args;
    (void)num_args;
    (void)results;
    (void)num_results;
    if (host->stops) wasm_runtime_interrupt(wasm_module_runtime(mod));
    return WASM_OK;
}

/* Lets the exception the export thrower throws leave the host call, at no cost in fuel. */
static wasm_error_t wasm_test_unwind_raise(wasm_module_t* mod, const wasm_value_t* args, uint32_t num_args,
                                           wasm_value_t* results, uint32_t num_results, void* userdata) {
    wasm_runtime_t* rt = wasm_module_runtime(mod);
    uint64_t fuel = wasm_runtime_fuel(rt);
    uint32_t func_idx = 0;
    wasm_error_t err;

    (void)num_results;
    (void)userdata;
    if (!wasm_find_export(mod, "thrower", NULL, &func_idx)) return WASM_ERR_MALFORMED;
    if (rt->meters_fuel) (void)wasm_runtime_set_fuel(rt, 1000);
    err = wasm__interp(mod, func_idx, (wasm_value_t*)args, num_args, results);
    if (rt->meters_fuel) (void)wasm_runtime_set_fuel(rt, fuel);
    return err;
}

static void wasm_test_unwind_bind(test_ctx* t, wasm_runtime_t* rt, const char* name, wasm_valtype_t param,
                                  wasm_valtype_t result, wasm_host_func_t func) {
    wasm_import_t imp;

    memset(&imp, 0, sizeof(imp));
    imp.module = "h";
    imp.name = name;
    imp.type.num_params = 1;
    imp.type.params = &param;
    imp.type.num_results = 1;
    imp.type.results = &result;
    imp.func = func;
    WASM_CHECK_OK(t, wasm_register_import(rt, &imp));
}

/* Loads sections in a new runtime whose stacks start as small as they can; returns NULL after a failed check. */
static wasm_module_t* wasm_test_unwind_load(test_ctx* t, wasm_test_unwind_host_t* host, int meter_fuel,
                                            const uint8_t* sections, uint32_t len) {
    wasm_config_t cfg;
    wasm_runtime_t* rt;
    wasm_module_t* m;

    wasm_config_default(&cfg);
    cfg.max_stack_values = 1u << 20;
    cfg.cont_stack_values = 1u << 20;
    cfg.initial_stack_values = 1;
    cfg.initial_call_depth = 1;
    cfg.cont_initial_stack_values = 1;
    cfg.cont_initial_call_depth = 1;
    cfg.max_function_locals = 0;
    cfg.meter_fuel = meter_fuel;
    rt = wasm_runtime_new(&wasm_test_allocator, &cfg);
    if (!rt) abort();
    wasm_test_unwind_bind(t, rt, "make", WASM_TYPE_I32, WASM_TYPE_ANYREF, wasm_test_unwind_make);
    wasm_test_unwind_bind(t, rt, "read", WASM_TYPE_ANYREF, WASM_TYPE_I32, wasm_test_unwind_read);
    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "gc", "()", wasm_test_unwind_gc, NULL));
    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "yield", "i(i)", wasm_test_unwind_yield, host));
    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "interrupt", "()", wasm_test_unwind_interrupt, host));
    WASM_CHECK_OK(t, wasm_bind_host_func(rt, "h", "raise", "i(i)", wasm_test_unwind_raise, NULL));
    m = wasm_test_load_sections(rt, sections, len);
    CHECK_MSG(t, m != NULL, "%s", rt->error_msg);
    if (!m) wasm_runtime_free(rt);
    return m;
}

static void wasm_test_unwind_free(wasm_module_t* m) {
    wasm_runtime_t* rt = m ? wasm_module_runtime(m) : NULL;

    wasm_module_free(m);
    wasm_runtime_free(rt);
}

/* Checks that name returns expected with step units of fuel at a time, or without setting any if step is 0, and a
 * collection at every stop, and that nothing it caught or suspended stays; returns the fuel it used. */
static uint64_t wasm_test_unwind_run(test_ctx* t, wasm_module_t* m, const wasm_test_unwind_host_t* host,
                                     const char* name, int32_t arg, int32_t expected, uint64_t step) {
    wasm_runtime_t* rt = wasm_module_runtime(m);
    wasm_value_t value = wasm_i32(arg);
    wasm_value_t result = wasm_i32(-1);
    uint64_t used = 0;
    uint32_t stops = 0;
    wasm_error_t err;

    if (step) WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
    err = wasm_call(m, name, &value, 1, &result, 1);
    while (wasm_runtime_suspended(rt) != WASM_OK && stops++ < 1000000u) {
        wasm_value_t answer = wasm_i32(host->answer);
        uint32_t num_answers = err == WASM_YIELD ? 1u : 0u;

        wasm_gc_collect(rt);
        if (step) {
            used += step - wasm_runtime_fuel(rt);
            WASM_CHECK_OK(t, wasm_runtime_set_fuel(rt, step));
        }
        err = wasm_runtime_resume(rt, num_answers ? &answer : NULL, num_answers, &result, 1);
    }
    CHECK_MSG(t, err == WASM_OK && result.of.i32 == expected, "%s(%d) in steps of %u: expected %d, got %d (%s)", name,
              (int)arg, (unsigned)step, (int)expected, (int)result.of.i32, rt->error_msg);
    CHECK(t, rt->exec == &rt->main_stack && rt->exec->sp == 0 && rt->exec->call_frame_sp == 0);
    CHECK_MSG(t, rt->held_exns.live == 0 && !rt->pending_exception.is_pending, "%s(%d) left %u exceptions held", name,
              (int)arg, (unsigned)rt->held_exns.live);
    wasm_gc_collect(rt);
    CHECK_MSG(t, rt->num_cont_stacks == 0 && rt->exns.live == 0, "%s(%d) left %u stacks and %u exceptions", name,
              (int)arg, (unsigned)rt->num_cont_stacks, (unsigned)rt->exns.live);
    return used + (step ? step - wasm_runtime_fuel(rt) : 0u);
}

typedef struct wasm_test_unwind_case_t {
    const char* name;
    int32_t arg;
    int32_t expected;
} wasm_test_unwind_case_t;

/* Runs every case at once, and in a metering runtime also with stops for each reason. */
static void wasm_test_unwind_check(test_ctx* t, const uint8_t* sections, uint32_t len,
                                   const wasm_test_unwind_case_t* cases, size_t count) {
    static const uint64_t steps[] = { 1, 2, 5, 1000 };
    wasm_test_unwind_host_t host = { 0, 0 };
    wasm_module_t* m = wasm_test_unwind_load(t, &host, 0, sections, len);
    size_t i;
    size_t j;

    for (i = 0; m && i < count; i++)
        (void)wasm_test_unwind_run(t, m, &host, cases[i].name, cases[i].arg, cases[i].expected, 0);
    wasm_test_unwind_free(m);
    m = wasm_test_unwind_load(t, &host, 1, sections, len);
    for (i = 0; m && i < count; i++) {
        uint64_t used;

        host.stops = 0;
        used = wasm_test_unwind_run(t, m, &host, cases[i].name, cases[i].arg, cases[i].expected, UINT64_C(1) << 40);
        for (j = 0; j < 2 * COUNTOF(steps); j++) {
            uint64_t step = steps[j / 2u];
            uint64_t step_used;

            host.stops = (int)(j % 2u);
            step_used = wasm_test_unwind_run(t, m, &host, cases[i].name, cases[i].arg, cases[i].expected, step);
            CHECK_MSG(t, step_used == used, "%s(%d) in steps of %u used %llu units, not %llu", cases[i].name,
                      (int)cases[i].arg, (unsigned)step, (unsigned long long)step_used, (unsigned long long)used);
        }
    }
    wasm_test_unwind_free(m);
}

TEST(test_unwind_handlers_see_the_operands_and_locals_of_the_throw) {
    static const wasm_test_unwind_case_t cases[] = {
        { "operands", 4, 1522537099 },
        { "operands", 5, -323269687 },
        { "operands", 6, 504446761 },
        { "operands", 7, 652104839 },
        { "to-loop", 5, 1641 },
        { "to-loop", 0, 0 },
        { "to-return", 3, 596 },
    };

    wasm_test_unwind_check(t, wasm_test_unwind_sections, sizeof(wasm_test_unwind_sections), cases, COUNTOF(cases));
}

TEST(test_unwind_legacy_clauses_hold_their_exceptions_until_left) {
    static const wasm_test_unwind_case_t cases[] = {
        { "leaves", 112, 14 },
        { "leaves", 113, 15 },
        { "leaves", 114, 16 },
        { "leaves", 115, 17 },
        { "leaves", 116, 49 },
        { "leaves", 117, 505 },
        { "leaves", 118, 49 },
        { "leaves", 119, 19 },
    };

    wasm_test_unwind_check(t, wasm_test_unwind_sections, sizeof(wasm_test_unwind_sections), cases, COUNTOF(cases));
}

TEST(test_unwind_searches_clauses_from_the_inside_out) {
    static const wasm_test_unwind_case_t cases[] = {
        { "clauses", 0, 10 },
        { "clauses", 1, 1020 },
        { "clauses", 2, 2002 },
        { "clauses", 3, 3000 },
        { "clauses", 4, 100 },
    };

    wasm_test_unwind_check(t, wasm_test_unwind_sections, sizeof(wasm_test_unwind_sections), cases, COUNTOF(cases));
}

TEST(test_unwind_suspended_frames_keep_their_operands) {
    static const wasm_test_unwind_case_t cases[] = {
        { "suspends", 5, 1482929375 },
        { "binds", 12, 102170 },
        { "throws-in", 6, 77 },
        { "handles-in-loop", 5, 1547 },
        { "handles-outside-catch", 3, 142687668 },
    };

    wasm_test_unwind_check(t, wasm_test_unwind_sections, sizeof(wasm_test_unwind_sections), cases, COUNTOF(cases));
}

TEST(test_unwind_works_in_wide_frames) {
    static const wasm_test_unwind_case_t cases[] = {
        { "wide", 4, 461 },
        { "wide", 100, 45773 },
    };

    wasm_test_unwind_check(t, wasm_test_unwind_wide_sections, sizeof(wasm_test_unwind_wide_sections), cases,
                           COUNTOF(cases));
}

#if WASM_REGISTER_VM
TEST(test_unwind_uncaught_exceptions_leave_a_backtrace) {
    static const wasm_test_unwind_case_t cases[] = { { "thrower", 1, 0 }, { "handles-outside-catch", 200, 0 } };
    wasm_test_unwind_host_t host = { 0, 0 };
    wasm_module_t* m =
        wasm_test_unwind_load(t, &host, 0, wasm_test_unwind_sections, sizeof(wasm_test_unwind_sections));
    size_t i;

    for (i = 0; m && i < COUNTOF(cases); i++) {
        wasm_runtime_t* rt = wasm_module_runtime(m);
        wasm_value_t arg = wasm_i32(cases[i].arg);
        wasm_value_t result;
        uint32_t expected = 0;
        uint32_t func_idx = UINT32_MAX;

        CHECK(t, wasm_find_export(m, cases[i].name, NULL, &expected));
        CHECK(t, wasm_call(m, cases[i].name, &arg, 1, &result, 1) == WASM_ERR_TRAP);
        CHECK_MSG(t, strstr(rt->error_msg, "uncaught exception") != NULL, "%s", rt->error_msg);
        CHECK(t, wasm_runtime_call_depth(rt) == 1);
        WASM_CHECK_OK(t, wasm_runtime_call_frame(rt, 0, NULL, &func_idx, NULL));
        CHECK(t, func_idx == expected);
        CHECK(t, rt->held_exns.live == 0 && rt->exec->call_frame_sp == 0);
    }
    wasm_test_unwind_free(m);
}
#endif

static const test_case exec_unwind_cases[] = {
    { "unwinding: a handler sees the operands below its label and the locals of the throw", test_unwind_handlers_see_the_operands_and_locals_of_the_throw },
    { "unwinding: legacy clauses hold what a rethrow needs until they are left in any way", test_unwind_legacy_clauses_hold_their_exceptions_until_left },
    { "unwinding: clauses are searched from the inside out, past delegates", test_unwind_searches_clauses_from_the_inside_out },
    { "unwinding: suspended and resuming frames keep their operands", test_unwind_suspended_frames_keep_their_operands },
    { "unwinding: frames of more than 65536 slots throw, catch, suspend, and resume", test_unwind_works_in_wide_frames },
#if WASM_REGISTER_VM
    { "unwinding: an uncaught exception leaves a backtrace from where it was thrown", test_unwind_uncaught_exceptions_leave_a_backtrace },
#endif
};
const test_suite exec_unwind_suite = { "exec.unwind", exec_unwind_cases, COUNTOF(exec_unwind_cases) };
