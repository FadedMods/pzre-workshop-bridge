-- Negative test. The count hook must stop this script before its own error.
for i = 1, 210000000 do end
error("instruction budget was skipped")
