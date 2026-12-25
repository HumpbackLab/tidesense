// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "sgm.h"
#include <algorithm>
#include <array>
#include <numeric>

// Independent check: recompute the samples directly from both XSobel images,
// then minimize over ALL predecessor disparities. No TPU grid or C906 state.
static void supportMatches(const std::array<cv::Mat,2>& images,SadResult& result) {
  using Costs=std::array<int,SGM_D>;
  int guide[SGM_ROWS][SGM_COLS]{}, strong[SGM_ROWS][SGM_COLS]{};
  for (int row=0;row<SGM_ROWS;++row) {
    std::array<Costs,SGM_COLS> costs{},sum{};
    for (int x=0;x<SGM_COLS;++x) {
      for (int j=-7;j<=7;++j) {
        auto l=images[0].ptr<uint8_t>(10+6*row+j)+40+8*x;
        auto r=images[1].ptr<uint8_t>(10+6*row+j)+40+8*x;
        for (int d=0;d<SGM_D;++d)
          for (int k=-7;k<=7;++k)
            costs[x][d]+=std::abs(int(l[k])-r[k-d]);
      }
    }
    for (int step:{1,-1}) {
      Costs previous{};
      for (int i=0;i<SGM_COLS;++i) {
        int x=step>0 ? i : SGM_COLS-1-i;
        int low=*std::min_element(previous.begin(),previous.end());
        Costs current{};
        for (int d=0;d<SGM_D;++d) {
          int best=INT_MAX;
          for (int k=0;k<SGM_D;++k) {
            int penalty=d==k ? 0 : std::abs(d-k)==1 ? SGM_P1 : SGM_P2;
            best=std::min(best,previous[k]+penalty);
          }
          current[d]=best-low+costs[x][d];
          sum[x][d]+=current[d];
        }
        previous=current;
      }
    }
    for (int col=0;col<SGM_COLS;++col) {
      auto& s=sum[col];
      int d=std::min_element(s.begin(),s.end())-s.begin();
      if (!d || d==SGM_D-1) continue;
      int other=INT_MAX;
      for (int i=0;i<SGM_D;++i) if (std::abs(d-i)>1) other=std::min(other,s[i]);
      if (other<=s[d]+s[d]*SGM_MARGIN/100) continue;
      guide[row][col]=d;
      int total=std::accumulate(costs[col].begin(),costs[col].end(),0);
      if (costs[col][d]<=total*SGM_STRONG_PERCENT/(100*SGM_D)) strong[row][col]=d;
    }
  }
  for (int row=0;row<SGM_ROWS;++row) {
    for (int col=0;col<SGM_COLS;++col) {
      int d=guide[row][col];
      if (!d) continue;
      bool supported=false;
      for (int r=std::max(0,row-1);r<=std::min(SGM_ROWS-1,row+1);++r)
        if (strong[r][col] && std::abs(strong[r][col]-d)<=1) supported=true;
      if (!supported) continue;
      for (int y=7+6*row;y<13+6*row;++y)
        for (int x=38+8*col;x<std::min(313,46+8*col);++x) {
          auto& competitor=result.competitor.at<uint16_t>(y,x);
          int cost=result.cost.at<uint16_t>(y,x);
          // Mark as passing the ordinary Linux uniqueness check only.
          if (cost<=SGM_COST_LIMIT && std::abs(result.disparity.at<uint8_t>(y,x)-d)<=1 &&
              competitor>cost+cost*SGM_LOCAL_MARGIN/100) competitor=65535;
        }
    }
  }
}
