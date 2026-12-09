`include "mini_uvm.svh"
package big_tb_pkg;
  import mini_uvm_pkg::*;
  class itm extends uvm_sequence_item;
    `mini_object_utils(itm)
    function new(string name = "itm"); super.new(name); endfunction
  endclass
  class b_seqr extends uvm_sequencer #(itm);
    `mini_component_utils(b_seqr)
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
  endclass
  class b_drv extends uvm_driver;
    `mini_component_utils(b_drv)
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
  endclass
  class b_mon extends uvm_monitor;
    `mini_component_utils(b_mon)
    uvm_analysis_port #(itm) ap;
    uvm_analysis_port #(itm) req_ap;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
  endclass
  class b_agent extends uvm_agent;
    `mini_component_utils(b_agent)
    b_drv drv; b_mon mon; b_seqr seqr;
    uvm_analysis_port #(itm) ap;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
    virtual function void build_phase(uvm_phase phase);
      mon = b_mon::type_id::create("mon", this);
      drv  = b_drv::type_id::create("drv", this);
      seqr = b_seqr::type_id::create("seqr", this);
    endfunction
    virtual function void connect_phase(uvm_phase phase);
      drv.seq_item_port.connect(seqr.seq_item_export);
      mon.ap.connect(ap);
    endfunction
  endclass
  class p_agent extends uvm_agent;
    `mini_component_utils(p_agent)
    b_mon mon;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
    virtual function void build_phase(uvm_phase phase);
      mon = b_mon::type_id::create("mon", this);
    endfunction
  endclass
  class b_pred extends uvm_component;
    `mini_component_utils(b_pred)
    uvm_analysis_imp #(itm, b_pred) in_a;
    uvm_analysis_imp #(itm, b_pred) in_b;
    uvm_analysis_port #(itm) exp_ap;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
  endclass
  class b_sb extends uvm_scoreboard;
    `mini_component_utils(b_sb)
    uvm_analysis_export #(itm) exp_export;
    uvm_analysis_export #(itm) act_export;
    uvm_analysis_imp #(itm, b_sb) irq_imp;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
  endclass
  class b_cov extends uvm_subscriber #(itm);
    `mini_component_utils(b_cov)
    uvm_analysis_imp #(itm, b_cov) aimp;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
    virtual function void write(itm t); endfunction
  endclass
  class b_vseqr extends uvm_sequencer_base;
    `mini_component_utils(b_vseqr)
    b_seqr m_seqr; b_seqr s_seqr; b_seqr c_seqr;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
  endclass
  class sub_env extends uvm_env;
    `mini_component_utils(sub_env)
    b_agent agt; b_sb sb;
    uvm_analysis_export #(itm) ext_export;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
    virtual function void build_phase(uvm_phase phase);
      agt = b_agent::type_id::create("agt", this);
      sb  = b_sb::type_id::create("sb", this);
    endfunction
    virtual function void connect_phase(uvm_phase phase);
      agt.mon.ap.connect(sb.act_export);
    endfunction
  endclass
  class big_env extends uvm_env;
    `mini_component_utils(big_env)
    b_agent m_agt; b_agent s_agt; b_agent c_agt; p_agent irq_agt;
    b_pred pred; b_sb sb; b_cov cov; b_cov cov2; b_vseqr vseqr; sub_env sub;
    uvm_tlm_analysis_fifo #(itm) fifo;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
    virtual function void build_phase(uvm_phase phase);
      m_agt   = b_agent::type_id::create("m_agt", this);
      s_agt   = b_agent::type_id::create("s_agt", this);
      c_agt   = b_agent::type_id::create("c_agt", this);
      irq_agt = p_agent::type_id::create("irq_agt", this);
      pred  = b_pred::type_id::create("pred", this);
      sb    = b_sb::type_id::create("sb", this);
      cov   = b_cov::type_id::create("cov", this);
      cov2  = b_cov::type_id::create("cov2", this);
      vseqr = b_vseqr::type_id::create("vseqr", this);
      sub   = sub_env::type_id::create("sub", this);
      fifo  = new("fifo", this);
    endfunction
    virtual function void connect_phase(uvm_phase phase);
      m_agt.ap.connect(pred.in_a);
      c_agt.mon.ap.connect(pred.in_b);
      pred.exp_ap.connect(sb.exp_export);
      s_agt.mon.ap.connect(sb.act_export);
      s_agt.mon.req_ap.connect(fifo.analysis_export);
      irq_agt.mon.ap.connect(sb.irq_imp);
      m_agt.mon.ap.connect(cov.aimp);
      s_agt.mon.ap.connect(cov2.aimp);
      c_agt.mon.ap.connect(sub.ext_export);
      m_agt.mon.req_ap.connect(sub.sb.exp_export);
      vseqr.m_seqr = m_agt.seqr;
      vseqr.s_seqr = s_agt.seqr;
      vseqr.c_seqr = c_agt.seqr;
    endfunction
  endclass
  class big_test extends uvm_test;
    `mini_component_utils(big_test)
    big_env env;
    function new(string name, uvm_component parent = null); super.new(name, parent); endfunction
    virtual function void build_phase(uvm_phase phase);
      env = big_env::type_id::create("env", this);
    endfunction
  endclass
endpackage
module big_tb_top;
  import mini_uvm_pkg::*;
  import big_tb_pkg::*;
  initial run_test("big_test");
endmodule
