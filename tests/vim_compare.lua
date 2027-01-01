-- Runs the cases of vim_compare.py in Neovim, writing one result per line, so that
-- the script can go on after a case that crashes Neovim.
local cases = vim.json.decode(io.open(vim.env.CASES):read("a"))
vim.o.shiftwidth = 4 vim.o.expandtab = true vim.o.swapfile = false vim.o.columns = 160 vim.o.lines = 60 vim.o.more = false vim.opt.shortmess:append("sWIcFS") vim.o.showmode = false
for _, c in ipairs(cases) do
  if vim.fn.reg_recording() ~= "" then vim.cmd("normal! q") end
  vim.cmd("silent! enew!")
  for r in ("abcdefghijklmnopqrstuvwxyz0123456789-"):gmatch(".") do vim.fn.setreg(r, {}) end
  vim.fn.setreg("/", "")
  vim.cmd("silent! nunmap Q")
  vim.bo.undolevels = -1
  vim.api.nvim_buf_set_lines(0, 0, -1, true, vim.split(c.text, "\n"))
  vim.bo.undolevels = 1000
  vim.api.nvim_win_set_cursor(0, { c.line + 1, c.col })
  pcall(function() vim.api.nvim_feedkeys(vim.api.nvim_replace_termcodes(c.keys, true, true, true), "tx", false) end)
  local p, l = vim.api.nvim_win_get_cursor(0), vim.api.nvim_get_current_line()
  io.write(vim.json.encode({ text = table.concat(vim.api.nvim_buf_get_lines(0, 0, -1, true), "\n"), line = p[1] - 1,
    col = vim.str_utfindex(l, "utf-16", math.min(p[2], #l)), reg = vim.fn.getreg('"') }), "\n")
  io.flush()
end
os.exit(0)
