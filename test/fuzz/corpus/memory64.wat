(module
  (memory (export "memory") i64 1 2)
  (global $sp (mut i64) (i64.const 1024))
  (data (i64.const 16) "corpus")
  (func (export "bulk") (param i64 i64)
    (memory.fill (local.get 0) (i32.const 170) (local.get 1))
    (memory.copy (i64.const 100) (i64.const 16) (i64.const 6)))
  (func (export "sum") (result i64) (local $i i64) (local $s i64)
    (global.set $sp (i64.sub (global.get $sp) (i64.const 16)))
    (block $done
      (loop $l
        (if (i64.lt_u (local.get $i) (i64.const 512))
          (then
            (i64.store offset=2048
              (i64.add (global.get $sp) (i64.mul (i64.extend_i32_u (i32.wrap_i64 (local.get $i))) (i64.const 8)))
              (local.get $i))
            (local.set $s (i64.add (local.get $s) (i64.load8_u (local.get $i))))
            (local.set $i (i64.add (local.get $i) (i64.const 1)))
            (br $l))
          (else (br $done)))))
    (global.set $sp (i64.add (global.get $sp) (i64.const 16)))
    (local.get $s))
  (func (export "grow") (param i64) (result i64)
    (drop (memory.grow (local.get 0)))
    (v128.store (i64.const 65520) (v128.load (i64.const 16)))
    (i64.load offset=65528 (local.get 0)))
  (func (export "oob") (result i32) (i32.load offset=8 (i64.const -8))))
